#include "plugins/PluginBridge.h"
#include "core/Log.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonValue>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QUrl>

namespace relay::plugins {

// ---------------------------------------------------------------------------
// PluginSettingsProxy
// ---------------------------------------------------------------------------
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
    if (isSecretKey(key) && secrets_) {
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
    }
    return defaultForKey(key);
}

void PluginSettingsProxy::set(const QString &key, const QVariant &value) {
    if (isSecretKey(key) && secrets_) {
        const QString secretKey = QStringLiteral("plugin:%1:%2").arg(manifest_.id, key);
        secrets_->writeSecret(secretKey, value.toString());
        emit changed(key, value);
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

// ---------------------------------------------------------------------------
// PluginPlayerProxy
// ---------------------------------------------------------------------------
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
        connect(mpv_, &relay::core::PlayerBackend::durationChanged, this, &PluginPlayerProxy::durationChanged);
        connect(mpv_, &relay::core::PlayerBackend::mediaEnded, this, &PluginPlayerProxy::ended);
    }
}

bool PluginPlayerProxy::hasMedia() const {
    return hasPerm(QStringLiteral("player.read")) && playback_ && playback_->isActive();
}

bool PluginPlayerProxy::isPaused() const {
    return hasPerm(QStringLiteral("player.read")) && mpv_ ? mpv_->isPaused() : true;
}

double PluginPlayerProxy::position() const {
    return hasPerm(QStringLiteral("player.read")) && mpv_ ? mpv_->position() : 0.0;
}

double PluginPlayerProxy::duration() const {
    return hasPerm(QStringLiteral("player.read")) && mpv_ ? mpv_->duration() : 0.0;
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

// ---------------------------------------------------------------------------
// PluginStorageProxy
// ---------------------------------------------------------------------------
PluginStorageProxy::PluginStorageProxy(const PluginManifest &manifest,
                                       QString dataDir,
                                       PluginSettingsProxy *settings,
                                       QObject *parent)
    : QObject(parent)
    , manifest_(manifest)
    , dataDir_(std::move(dataDir))
    , settings_(settings) {}

QString PluginStorageProxy::resolveRoot(const QString &baseDirSettingKey) const {
    if (!baseDirSettingKey.isEmpty() && manifest_.permissions.contains(QStringLiteral("storage.userDir")) &&
        settings_) {
        const QString userDir = settings_->get(baseDirSettingKey).toString().trimmed();
        if (!userDir.isEmpty()) {
            QDir().mkpath(userDir);
            return userDir;
        }
    }
    QDir().mkpath(dataDir_);
    return dataDir_;
}

QString PluginStorageProxy::resolveTarget(const QString &relativePath, const QString &baseDirSettingKey) const {
    if (!manifest_.permissions.contains(QStringLiteral("storage"))) return {};
    return resolveContainedPath(resolveRoot(baseDirSettingKey), relativePath);
}

QVariant PluginStorageProxy::readJson(const QString &relativePath, const QString &baseDirSettingKey) const {
    const QString target = resolveTarget(relativePath, baseDirSettingKey);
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
    const QString target = resolveTarget(relativePath, baseDirSettingKey);
    if (target.isEmpty()) return false;

    const QFileInfo fi(target);
    if (!QDir().mkpath(fi.absolutePath())) return false;

    const QJsonDocument doc = QJsonDocument::fromVariant(value);
    QSaveFile out(target);
    if (!out.open(QIODevice::WriteOnly)) return false;
    out.write(doc.toJson(QJsonDocument::Indented));
    return out.commit();
}

bool PluginStorageProxy::exists(const QString &relativePath, const QString &baseDirSettingKey) const {
    const QString target = resolveTarget(relativePath, baseDirSettingKey);
    return !target.isEmpty() && QFileInfo::exists(target);
}

QStringList PluginStorageProxy::listFiles(const QString &relativeDir, const QString &baseDirSettingKey) const {
    if (!manifest_.permissions.contains(QStringLiteral("storage"))) return {};
    const QString root = resolveRoot(baseDirSettingKey);
    const QString dirPath = relativeDir.isEmpty() ? root : resolveContainedPath(root, relativeDir);
    if (dirPath.isEmpty()) return {};
    return QDir(dirPath).entryList(QDir::Files | QDir::NoDotAndDotDot);
}

QString PluginStorageProxy::resolveFileUrl(const QString &relativePath, const QString &baseDirSettingKey) const {
    const QString target = resolveTarget(relativePath, baseDirSettingKey);
    if (target.isEmpty()) return {};
    return QUrl::fromLocalFile(target).toString();
}

// ---------------------------------------------------------------------------
// PluginUiProxy
// ---------------------------------------------------------------------------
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

// ---------------------------------------------------------------------------
// PluginHttpProxy
// ---------------------------------------------------------------------------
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
    const QVariantMap headers = options.value(QStringLiteral("headers")).toMap();
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it) {
        req.setRawHeader(it.key().toUtf8(), it.value().toString().toUtf8());
    }

    const QByteArray method = options.value(QStringLiteral("method"), QStringLiteral("GET")).toString().toUpper().toUtf8();
    const QByteArray body = options.value(QStringLiteral("body")).toString().toUtf8();
    QNetworkReply *reply = nam_->sendCustomRequest(req, method, body);

    connect(reply, &QNetworkReply::finished, this, [reply, cb]() mutable {
        reply->deleteLater();
        if (!cb.isCallable()) return;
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

// ---------------------------------------------------------------------------
// PluginBridge
// ---------------------------------------------------------------------------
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
    , http_(manifest_, nam, this) {}

} // namespace relay::plugins
