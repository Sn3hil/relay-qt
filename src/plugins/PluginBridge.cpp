#include "plugins/PluginBridge.h"
#include "plugins/SyncplayClient.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QJSEngine>
#include <QJsonDocument>
#include <QJsonValue>
#include <QMimeDatabase>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>

namespace relay::plugins {
namespace {

constexpr qint64 kDefaultMaxDownloadBytes = 25LL * 1024 * 1024;
constexpr qint64 kMaxTextReadBytes = 16LL * 1024 * 1024;
constexpr qsizetype kMaxProcessOutputBytes = 2 * 1024 * 1024;

QString sanitizeDispositionParam(QString s) {
    s.replace(QLatin1Char('"'), QLatin1Char('_'));
    s.replace(QLatin1Char('\r'), QLatin1Char('_'));
    s.replace(QLatin1Char('\n'), QLatin1Char('_'));
    return s;
}

QVariantMap makeProcessResult(bool ok,
                              int exitCode,
                              bool timedOut,
                              bool canceled,
                              const QString &stdoutText,
                              const QString &stderrText,
                              const QString &errorText) {
    return {
        {QStringLiteral("ok"), ok},
        {QStringLiteral("exitCode"), exitCode},
        {QStringLiteral("timedOut"), timedOut},
        {QStringLiteral("canceled"), canceled},
        {QStringLiteral("stdout"), stdoutText},
        {QStringLiteral("stderr"), stderrText},
        {QStringLiteral("error"), errorText},
    };
}

void invokeJsWithMap(QObject *ctx, QJSValue cb, const QVariantMap &map) {
    if (!cb.isCallable()) return;
    QJSEngine *eng = ctx ? qjsEngine(ctx) : nullptr;
    if (!eng && ctx && ctx->parent()) {
        eng = qjsEngine(ctx->parent());
    }
    if (eng) {
        cb.call({eng->toScriptValue(map)});
    } else {
        cb.call({});
    }
}

void invokeJsWithMapAsync(QObject *ctx, QJSValue cb, const QVariantMap &map) {
    if (!cb.isCallable() || !ctx) return;
    QPointer<QObject> safeCtx(ctx);
    QTimer::singleShot(0, ctx, [safeCtx, cb, map]() mutable {
        if (!safeCtx) return;
        invokeJsWithMap(safeCtx.data(), std::move(cb), map);
    });
}

}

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

QStringList PluginStorageProxy::allConfiguredUserRoots() const {
    QStringList roots;
    if (!manifest_.permissions.contains(QStringLiteral("storage.userDir")) || !settings_) {
        return roots;
    }
    for (const QVariant &v : manifest_.settingsSchema) {
        const QVariantMap field = v.toMap();
        if (field.value(QStringLiteral("type")).toString() == QLatin1String("directory")) {
            const QString key = field.value(QStringLiteral("key")).toString();
            const QString val = settings_->get(key).toString().trimmed();
            if (!val.isEmpty() && !roots.contains(val)) {
                roots.append(val);
            }
        }
    }
    return roots;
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
                                          bool createDirs,
                                          bool requireStoragePerm) const {
    if (requireStoragePerm && !manifest_.permissions.contains(QStringLiteral("storage"))) return {};
    return resolveContainedPath(resolveRoot(baseDirSettingKey, createDirs), relativePath);
}

QString PluginStorageProxy::resolveContainedFile(const QString &pathOrRelativePath,
                                                 const QString &baseDirSettingKey,
                                                 bool requireStoragePerm) const {
    if (requireStoragePerm && !manifest_.permissions.contains(QStringLiteral("storage"))) return {};
    QString trimmed = pathOrRelativePath.trimmed();
    if (trimmed.isEmpty()) return {};
    if (trimmed.startsWith(QLatin1String("file://"), Qt::CaseInsensitive)) {
        const QUrl url(trimmed);
        if (!url.isLocalFile()) return {};
        trimmed = url.toLocalFile();
    }

    const QFileInfo fi(trimmed);
    if (!fi.isAbsolute()) {
        return resolveTarget(trimmed, baseDirSettingKey, false, requireStoragePerm);
    }

    if (!baseDirSettingKey.isEmpty()) {
        const QString root = resolveRoot(baseDirSettingKey, false);
        return resolveContainedAbsoluteOrRelativePath(root, trimmed, false);
    }

    if (const QString inData = resolveContainedAbsoluteOrRelativePath(dataDir_, trimmed, false);
        !inData.isEmpty()) {
        return inData;
    }
    for (const QString &userRoot : allConfiguredUserRoots()) {
        if (const QString inUser = resolveContainedAbsoluteOrRelativePath(userRoot, trimmed, false);
            !inUser.isEmpty()) {
            return inUser;
        }
    }
    return {};
}

QString PluginStorageProxy::resolveContainedDir(const QString &relativeOrEmptyDir,
                                                const QString &baseDirSettingKey,
                                                bool createDirs) const {
    if (!manifest_.permissions.contains(QStringLiteral("storage"))) return {};
    const QString root = resolveRoot(baseDirSettingKey, createDirs);
    const QString trimmed = relativeOrEmptyDir.trimmed();
    if (trimmed.isEmpty() || trimmed == QLatin1String(".")) {
        return root;
    }
    const QString sub = resolveContainedPath(root, trimmed);
    if (!sub.isEmpty() && createDirs) {
        QDir().mkpath(sub);
    }
    return sub;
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

QString PluginStorageProxy::readText(const QString &relativePath, const QString &baseDirSettingKey) const {
    const QString target = resolveTarget(relativePath, baseDirSettingKey, false);
    if (target.isEmpty()) return {};

    QFile f(target);
    if (!f.open(QIODevice::ReadOnly)) return {};
    if (f.size() > kMaxTextReadBytes) return {};
    return QString::fromUtf8(f.read(kMaxTextReadBytes));
}

bool PluginStorageProxy::writeText(const QString &relativePath,
                                   const QString &text,
                                   const QString &baseDirSettingKey,
                                   bool append) {
    const QString target = resolveTarget(relativePath, baseDirSettingKey, true);
    if (target.isEmpty()) return false;

    const QFileInfo fi(target);
    if (!QDir().mkpath(fi.absolutePath())) return false;

    const QByteArray bytes = text.toUtf8();
    if (append) {
        QFile out(target);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Append)) return false;
        return out.write(bytes) == bytes.size();
    }

    QSaveFile out(target);
    if (!out.open(QIODevice::WriteOnly)) return false;
    if (out.write(bytes) != bytes.size()) {
        out.cancelWriting();
        return false;
    }
    return out.commit();
}

bool PluginStorageProxy::remove(const QString &relativePath, const QString &baseDirSettingKey) {
    const QString target = resolveTarget(relativePath, baseDirSettingKey, false);
    if (target.isEmpty()) return false;
    const QFileInfo fi(target);
    if (!fi.exists() || !fi.isFile()) return false;
    return QFile::remove(target);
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

QString PluginStorageProxy::resolveFilePath(const QString &relativePath, const QString &baseDirSettingKey) const {
    return resolveTarget(relativePath, baseDirSettingKey, false);
}

QString PluginStorageProxy::resolveFileUrl(const QString &relativePath, const QString &baseDirSettingKey) const {
    const QString target = resolveTarget(relativePath, baseDirSettingKey, false);
    if (target.isEmpty()) return {};
    return QUrl::fromLocalFile(target).toString();
}

PluginPlayerProxy::PluginPlayerProxy(const PluginManifest &manifest,
                                     QString dataDir,
                                     PluginStorageProxy *storage,
                                     relay::core::PlaybackCoordinator *playback,
                                     relay::player::MpvController *mpv,
                                     QObject *parent)
    : QObject(parent)
    , manifest_(manifest)
    , dataDir_(std::move(dataDir))
    , storage_(storage)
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

QString PluginPlayerProxy::filename() const {
    return hasPerm(QStringLiteral("player.read")) && playback_ ? playback_->currentFilename() : QString();
}

QString PluginPlayerProxy::year() const {
    return hasPerm(QStringLiteral("player.read")) && playback_ ? playback_->currentYear() : QString();
}

int PluginPlayerProxy::tmdbId() const {
    return hasPerm(QStringLiteral("player.read")) && playback_ ? playback_->currentTmdbId() : 0;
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

QVariantMap PluginPlayerProxy::addExternalSubtitle(const QString &pathOrRelativePath,
                                                   const QString &title,
                                                   const QString &lang) {
    if (!hasPerm(QStringLiteral("player.control")) || !mpv_) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("error"), QStringLiteral("Missing 'player.control' permission")},
        };
    }
    const QString resolved = storage_
        ? storage_->resolveContainedFile(pathOrRelativePath, QString(), false)
        : resolveContainedAbsoluteOrRelativePath(dataDir_, pathOrRelativePath, false);
    const QFileInfo fi(resolved);
    if (resolved.isEmpty() || !fi.exists() || !fi.isFile()) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("error"), QStringLiteral("Subtitle file not found inside plugin storage")},
        };
    }
    mpv_->addExternalSubtitle(resolved, title, lang);
    return {
        {QStringLiteral("ok"), true},
        {QStringLiteral("path"), resolved},
        {QStringLiteral("error"), QString()},
    };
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
                                 PluginStorageProxy *storage,
                                 QNetworkAccessManager *nam,
                                 QObject *parent)
    : QObject(parent)
    , manifest_(manifest)
    , storage_(storage)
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
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setMaximumRedirectsAllowed(5);
    const int timeoutMs = std::clamp(options.value(QStringLiteral("timeoutMs"), 15000).toInt(), 1000, 60000);
    req.setTransferTimeout(timeoutMs);
    const QVariantMap headers = options.value(QStringLiteral("headers")).toMap();
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it) {
        req.setRawHeader(it.key().toUtf8(), it.value().toString().toUtf8());
    }

    QNetworkReply *reply = nullptr;
    const QVariantMap multiFields = options.value(QStringLiteral("multipartFields")).toMap();
    const QVariantList multiFiles = options.value(QStringLiteral("multipartFiles")).toList();
    if (!multiFields.isEmpty() || !multiFiles.isEmpty()) {
        if (!multiFiles.isEmpty() && !manifest_.permissions.contains(QStringLiteral("storage"))) {
            if (cb.isCallable()) {
                cb.call({QStringLiteral("Missing 'storage' permission for multipart file upload")});
            }
            return;
        }
        auto *multiPart = new QHttpMultiPart(QHttpMultiPart::FormDataType);
        for (auto it = multiFields.constBegin(); it != multiFields.constEnd(); ++it) {
            QHttpPart textPart;
            textPart.setHeader(QNetworkRequest::ContentDispositionHeader,
                               QStringLiteral("form-data; name=\"%1\"").arg(sanitizeDispositionParam(it.key())));
            textPart.setBody(it.value().toString().toUtf8());
            multiPart->append(textPart);
        }

        QMimeDatabase mimeDb;
        for (const QVariant &fv : multiFiles) {
            const QVariantMap spec = fv.toMap();
            const QString fieldName = spec.value(QStringLiteral("name"), QStringLiteral("file")).toString();
            const QString relOrPath = spec.value(QStringLiteral("path")).toString();
            const QString baseKey = spec.value(QStringLiteral("baseDirSettingKey")).toString();
            const QString resolvedPath = storage_
                ? storage_->resolveContainedFile(relOrPath, baseKey, true)
                : QString();
            if (resolvedPath.isEmpty()) {
                delete multiPart;
                if (cb.isCallable()) {
                    cb.call({QStringLiteral("Invalid multipart file path outside plugin storage")});
                }
                return;
            }
            auto *file = new QFile(resolvedPath, multiPart);
            if (!file->open(QIODevice::ReadOnly)) {
                delete multiPart;
                if (cb.isCallable()) {
                    cb.call({QStringLiteral("Cannot open multipart file: %1").arg(file->errorString())});
                }
                return;
            }
            const QFileInfo fi(resolvedPath);
            const QString uploadFilename = sanitizeDispositionParam(
                spec.value(QStringLiteral("filename"), fi.fileName()).toString());
            QString mimeType = spec.value(QStringLiteral("mimeType")).toString().trimmed();
            if (mimeType.isEmpty()) {
                mimeType = mimeDb.mimeTypeForFile(fi).name();
            }
            QHttpPart filePart;
            filePart.setHeader(QNetworkRequest::ContentTypeHeader, mimeType);
            filePart.setHeader(
                QNetworkRequest::ContentDispositionHeader,
                QStringLiteral("form-data; name=\"%1\"; filename=\"%2\"")
                    .arg(sanitizeDispositionParam(fieldName), uploadFilename));
            filePart.setBodyDevice(file);
            multiPart->append(filePart);
        }

        reply = nam_->post(req, multiPart);
        multiPart->setParent(reply);
    } else {
        const QByteArray method =
            options.value(QStringLiteral("method"), QStringLiteral("GET")).toString().toUpper().toUtf8();
        const QVariant rawBody = options.value(QStringLiteral("body"));
        QByteArray body;
        if (rawBody.typeId() == QMetaType::QVariantMap || rawBody.typeId() == QMetaType::QVariantList) {
            body = QJsonDocument::fromVariant(rawBody).toJson(QJsonDocument::Compact);
        } else if (rawBody.isValid() && !rawBody.isNull()) {
            body = rawBody.toString().toUtf8();
        }
        reply = nam_->sendCustomRequest(req, method, body);
    }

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

void PluginHttpProxy::downloadToFile(const QVariantMap &options,
                                     const QString &relativePath,
                                     const QJSValue &callback) {
    QJSValue cb = callback;
    const auto makeDlMap = [](bool ok,
                              int status,
                              qint64 bytes,
                              const QString &path,
                              const QString &fileUrl,
                              const QString &headerHex,
                              const QString &bodyPreview,
                              const QString &error) -> QVariantMap {
        return {
            {QStringLiteral("ok"), ok},
            {QStringLiteral("status"), status},
            {QStringLiteral("bytes"), bytes},
            {QStringLiteral("path"), path},
            {QStringLiteral("fileUrl"), fileUrl},
            {QStringLiteral("headerHex"), headerHex},
            {QStringLiteral("bodyPreview"), bodyPreview},
            {QStringLiteral("error"), error},
        };
    };

    if (!manifest_.permissions.contains(QStringLiteral("network")) ||
        !manifest_.permissions.contains(QStringLiteral("storage")) || !nam_ || !storage_) {
        invokeJsWithMapAsync(this, std::move(cb),
                             makeDlMap(false, 0, 0, {}, {}, {}, {},
                                       QStringLiteral("Missing 'network' or 'storage' permission")));
        return;
    }

    const QUrl url(options.value(QStringLiteral("url")).toString());
    if (!url.isValid() || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))) {
        invokeJsWithMapAsync(this, std::move(cb),
                             makeDlMap(false, 0, 0, {}, {}, {}, {}, QStringLiteral("Invalid HTTP(S) URL")));
        return;
    }

    const QString baseDirKey = options.value(QStringLiteral("baseDirSettingKey")).toString();
    const QString target = storage_->resolveTarget(relativePath, baseDirKey, true, true);
    if (target.isEmpty()) {
        invokeJsWithMapAsync(this, std::move(cb),
                             makeDlMap(false, 0, 0, {}, {}, {}, {}, QStringLiteral("Invalid target file path")));
        return;
    }

    const qint64 maxBytes = std::clamp(
        options.value(QStringLiteral("maxBytes"), kDefaultMaxDownloadBytes).toLongLong(),
        1024LL,
        kDefaultMaxDownloadBytes);

    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setMaximumRedirectsAllowed(5);
    const int timeoutMs = std::clamp(options.value(QStringLiteral("timeoutMs"), 20000).toInt(), 1000, 60000);
    req.setTransferTimeout(timeoutMs);
    const QVariantMap headers = options.value(QStringLiteral("headers")).toMap();
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it) {
        req.setRawHeader(it.key().toUtf8(), it.value().toString().toUtf8());
    }

    QNetworkReply *reply = nam_->get(req);
    auto tooLarge = std::make_shared<bool>(false);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply, maxBytes, tooLarge](qint64 recv, qint64 total) {
        if (recv > maxBytes || (total > 0 && total > maxBytes)) {
            *tooLarge = true;
            reply->abort();
        }
    });

    QPointer<PluginHttpProxy> self(this);
    connect(reply, &QNetworkReply::finished, reply,
            [reply, self, cb, target, maxBytes, tooLarge, makeDlMap]() mutable {
        reply->deleteLater();
        if (!self || !cb.isCallable()) return;

        auto emitResult = [&self, &cb](const QVariantMap &res) {
            invokeJsWithMap(self.data(), std::move(cb), res);
        };

        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (*tooLarge) {
            emitResult(makeDlMap(false, status, 0, {}, {}, {}, {},
                                 QStringLiteral("Download exceeds %1 byte limit").arg(maxBytes)));
            return;
        }

        const QByteArray payload = reply->readAll();
        const QString headerHex = QString::fromLatin1(payload.left(16).toHex());
        const QString preview = QString::fromUtf8(payload.left(512));

        if (payload.size() > maxBytes) {
            emitResult(makeDlMap(false, status, payload.size(), {}, {}, headerHex, preview,
                                 QStringLiteral("Download exceeds %1 byte limit").arg(maxBytes)));
            return;
        }

        if (reply->error() != QNetworkReply::NoError) {
            emitResult(makeDlMap(false, status, payload.size(), {}, {}, headerHex, preview,
                                 reply->errorString()));
            return;
        }

        if (status < 200 || status >= 300) {
            emitResult(makeDlMap(false, status, payload.size(), {}, {}, headerHex, preview,
                                 QStringLiteral("HTTP %1").arg(status)));
            return;
        }

        if (payload.isEmpty()) {
            emitResult(makeDlMap(false, status, 0, {}, {}, headerHex, {},
                                 QStringLiteral("Empty response body")));
            return;
        }

        const QFileInfo fi(target);
        if (!QDir().mkpath(fi.absolutePath())) {
            emitResult(makeDlMap(false, status, payload.size(), {}, {}, headerHex, {},
                                 QStringLiteral("Failed to create target directory")));
            return;
        }

        QSaveFile out(target);
        if (!out.open(QIODevice::WriteOnly) || out.write(payload) != payload.size() || !out.commit()) {
            out.cancelWriting();
            emitResult(makeDlMap(false, status, payload.size(), {}, {}, headerHex, {},
                                 QStringLiteral("Failed to save downloaded file")));
            return;
        }

        emitResult(makeDlMap(true, status, payload.size(), target, QUrl::fromLocalFile(target).toString(),
                             headerHex, QString(), QString()));
    });
}

PluginProcessProxy::PluginProcessProxy(const PluginManifest &manifest,
                                       QString dataDir,
                                       PluginStorageProxy *storage,
                                       QObject *parent)
    : QObject(parent)
    , manifest_(manifest)
    , dataDir_(std::move(dataDir))
    , storage_(storage) {}

PluginProcessProxy::~PluginProcessProxy() {
    const auto allJobs = jobs_.values();
    jobs_.clear();
    for (const auto &job : allJobs) {
        if (job->timer) {
            job->timer->stop();
            job->timer->deleteLater();
        }
        if (job->proc) {
            job->proc->disconnect();
            if (job->proc->state() != QProcess::NotRunning) {
                job->proc->kill();
                job->proc->waitForFinished(300);
            }
            job->proc->deleteLater();
        }
    }
}

QString PluginProcessProxy::resolveExecutable(const QString &program, QString *errorOut) const {
    const QString trimmed = program.trimmed();
    if (trimmed.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Executable name is empty");
        return {};
    }
    if (trimmed.contains(QLatin1Char('/')) || trimmed.contains(QLatin1Char('\\'))) {
        const QString contained = resolveContainedAbsoluteOrRelativePath(manifest_.rootDir, trimmed, false);
        const QFileInfo fi(contained);
        if (contained.isEmpty() || !fi.exists() || !fi.isFile() || !fi.isExecutable()) {
            if (errorOut) *errorOut = QStringLiteral("Executable path is not inside plugin root or not executable");
            return {};
        }
        return contained;
    }

    const QString found = QStandardPaths::findExecutable(trimmed);
    if (found.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Executable '%1' not found on PATH").arg(trimmed);
        return {};
    }
    return found;
}

int PluginProcessProxy::run(const QString &program,
                            const QStringList &args,
                            const QJSValue &callback) {
    return run(program, args, QVariantMap{}, callback);
}

int PluginProcessProxy::run(const QString &program,
                            const QStringList &args,
                            const QVariantMap &options,
                            const QJSValue &callback) {
    if (!manifest_.permissions.contains(QStringLiteral("process"))) {
        invokeJsWithMapAsync(this, callback, makeProcessResult(false, -1, false, false, {}, {},
                                                               QStringLiteral("Missing 'process' permission")));
        return -1;
    }

    QString execErr;
    const QString executable = resolveExecutable(program, &execErr);
    if (executable.isEmpty()) {
        invokeJsWithMapAsync(this, callback, makeProcessResult(false, -1, false, false, {}, {}, execErr));
        return -1;
    }

    QString workDir = dataDir_;
    const QString reqWorkDir = options.value(QStringLiteral("workingDir")).toString().trimmed();
    const QString baseKey = options.value(QStringLiteral("baseDirSettingKey")).toString();
    if (reqWorkDir == QLatin1String("pluginRoot")) {
        workDir = manifest_.rootDir;
    } else if (!reqWorkDir.isEmpty() || !baseKey.isEmpty()) {
        workDir = storage_ ? storage_->resolveContainedDir(reqWorkDir, baseKey, true) : QString();
        if (workDir.isEmpty()) {
            invokeJsWithMapAsync(this, callback,
                                 makeProcessResult(false, -1, false, false, {}, {},
                                                   QStringLiteral("Invalid working directory outside plugin storage")));
            return -1;
        }
    } else {
        QDir().mkpath(workDir);
    }

    const int jobId = nextJobId_++;
    auto job = std::make_shared<ProcessJob>();
    job->id = jobId;
    job->callback = callback;
    job->proc = new QProcess(this);
    job->proc->setWorkingDirectory(workDir);
    job->timer = new QTimer(this);
    job->timer->setSingleShot(true);
    const int timeoutMs = std::clamp(options.value(QStringLiteral("timeoutMs"), 15000).toInt(), 500, 60000);
    job->timer->setInterval(timeoutMs);

    jobs_.insert(jobId, job);

    connect(job->proc, &QProcess::readyReadStandardOutput, this, [job]() {
        if (job->stdoutBuf.size() < kMaxProcessOutputBytes) {
            job->stdoutBuf.append(
                job->proc->readAllStandardOutput().left(kMaxProcessOutputBytes - job->stdoutBuf.size()));
        } else {
            job->proc->readAllStandardOutput();
        }
    });

    connect(job->proc, &QProcess::readyReadStandardError, this, [job]() {
        if (job->stderrBuf.size() < kMaxProcessOutputBytes) {
            job->stderrBuf.append(
                job->proc->readAllStandardError().left(kMaxProcessOutputBytes - job->stderrBuf.size()));
        } else {
            job->proc->readAllStandardError();
        }
    });

    connect(job->timer, &QTimer::timeout, this, [this, jobId]() {
        auto job = jobs_.value(jobId);
        if (!job || job->completed) return;
        job->timedOut = true;
        if (job->proc && job->proc->state() != QProcess::NotRunning) {
            job->proc->kill();
        } else {
            finishJob(jobId, false, -1, QStringLiteral("Process timed out"));
        }
    });

    connect(job->proc, &QProcess::finished, this,
            [this, jobId](int exitCode, QProcess::ExitStatus exitStatus) {
        auto job = jobs_.value(jobId);
        if (!job || job->completed) return;
        QString err;
        bool ok = (exitStatus == QProcess::NormalExit && exitCode == 0 && !job->timedOut && !job->canceled);
        if (job->timedOut) {
            err = QStringLiteral("Process timed out");
        } else if (job->canceled) {
            err = QStringLiteral("Process canceled");
        } else if (exitStatus != QProcess::NormalExit) {
            err = QStringLiteral("Process crashed");
        } else if (exitCode != 0) {
            const QString stderrFirst =
                QString::fromUtf8(job->stderrBuf).trimmed().section(QLatin1Char('\n'), 0, 0);
            err = stderrFirst.isEmpty() ? QStringLiteral("Exited with status %1").arg(exitCode) : stderrFirst;
        }
        finishJob(jobId, ok, exitCode, err);
    });

    connect(job->proc, &QProcess::errorOccurred, this, [this, jobId](QProcess::ProcessError pe) {
        if (pe == QProcess::FailedToStart) {
            auto job = jobs_.value(jobId);
            if (!job || job->completed) return;
            finishJob(jobId, false, -1, job->proc ? job->proc->errorString() : QStringLiteral("Failed to start"));
        }
    });

    job->timer->start();
    job->proc->start(executable, args);
    return jobId;
}

bool PluginProcessProxy::cancel(int jobId) {
    auto job = jobs_.value(jobId);
    if (!job || job->completed) return false;
    job->canceled = true;
    finishJob(jobId, false, -1, QStringLiteral("Process canceled"));
    return true;
}

void PluginProcessProxy::finishJob(int jobId, bool ok, int exitCode, const QString &errorMsg) {
    auto job = jobs_.take(jobId);
    if (!job || job->completed) return;
    job->completed = true;

    if (job->timer) {
        job->timer->stop();
        job->timer->deleteLater();
        job->timer = nullptr;
    }
    if (job->proc) {
        job->proc->disconnect();
        if (job->proc->state() != QProcess::NotRunning) {
            job->proc->kill();
            job->proc->waitForFinished(100);
        } else {
            if (job->stdoutBuf.size() < kMaxProcessOutputBytes) {
                job->stdoutBuf.append(
                    job->proc->readAllStandardOutput().left(kMaxProcessOutputBytes - job->stdoutBuf.size()));
            }
            if (job->stderrBuf.size() < kMaxProcessOutputBytes) {
                job->stderrBuf.append(
                    job->proc->readAllStandardError().left(kMaxProcessOutputBytes - job->stderrBuf.size()));
            }
        }
        job->proc->deleteLater();
        job->proc = nullptr;
    }

    if (job->callback.isCallable()) {
        const QVariantMap res = makeProcessResult(
            ok,
            exitCode,
            job->timedOut,
            job->canceled,
            QString::fromUtf8(job->stdoutBuf),
            QString::fromUtf8(job->stderrBuf),
            errorMsg);
        invokeJsWithMap(this, std::move(job->callback), res);
    }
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
    , storage_(manifest_, dataDir_, &settings_, this)
    , player_(manifest_, dataDir_, &storage_, playback, mpv, this)
    , ui_(manifest_.id, app, this)
    , http_(manifest_, &storage_, nam, this)
    , process_(manifest_, dataDir_, &storage_, this) {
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
