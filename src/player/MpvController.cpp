#include "player/MpvController.h"
#include "core/KeybindUtils.h"
#include "core/Log.h"
#include "core/MpvConfigResolver.h"

#include <mpv/client.h>

#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QUrl>

#include <algorithm>
#include <clocale>
#include <cmath>
#include <cstring>

namespace relay::player {
namespace {

enum ObservedProp : quint64 {
    PropTimePos = 1,
    PropDuration,
    PropPause,
    PropPausedForCache,
    PropDemuxerCacheTime,
    PropDemuxerCacheDuration,
    PropDemuxerCacheState,
    PropVolume,
    PropMute,
    PropSpeed,
    PropBrightness,
    PropContrast,
    PropGamma,
    PropSaturation,
    PropHue,
    PropSubPos,
    PropAudioDelay,
    PropSubDelay,
    PropSubVisibility,
    PropTrackList,
    PropChapterList,
};

QString mpvMapString(const mpv_node_list *list, const char *key) {
    if (!list) return {};
    for (int i = 0; i < list->num; ++i) {
        if (list->keys[i] && std::strcmp(list->keys[i], key) == 0 &&
            list->values[i].format == MPV_FORMAT_STRING && list->values[i].u.string) {
            return QString::fromUtf8(list->values[i].u.string);
        }
    }
    return {};
}

qint64 mpvMapInt64(const mpv_node_list *list, const char *key, qint64 fallback = 0) {
    if (!list) return fallback;
    for (int i = 0; i < list->num; ++i) {
        if (list->keys[i] && std::strcmp(list->keys[i], key) == 0 &&
            list->values[i].format == MPV_FORMAT_INT64) {
            return list->values[i].u.int64;
        }
    }
    return fallback;
}

double mpvMapDouble(const mpv_node_list *list, const char *key, double fallback = 0.0) {
    if (!list) return fallback;
    for (int i = 0; i < list->num; ++i) {
        if (list->keys[i] && std::strcmp(list->keys[i], key) == 0 &&
            list->values[i].format == MPV_FORMAT_DOUBLE) {
            return list->values[i].u.double_;
        }
    }
    return fallback;
}

bool mpvMapFlag(const mpv_node_list *list, const char *key, bool fallback = false) {
    if (!list) return fallback;
    for (int i = 0; i < list->num; ++i) {
        if (list->keys[i] && std::strcmp(list->keys[i], key) == 0 &&
            list->values[i].format == MPV_FORMAT_FLAG) {
            return list->values[i].u.flag != 0;
        }
    }
    return fallback;
}

}

MpvController::MpvController(relay::core::Config *config, QObject *parent)
    : relay::core::PlayerBackend(parent)
    , config_(config) {
    initMpv();
    if (config_) {
        connect(config_, &relay::core::Config::mpvConfigChanged, this, &MpvController::reloadConfig);
    }
}

MpvController::~MpvController() {
    pendingLoadStream_.reset();
    pendingMpvRecreate_ = false;
    renderHosts_.clear();
    destroyMpv();
}

void MpvController::registerRenderHost(const std::weak_ptr<MpvRenderHost> &host) {
    pruneRenderHosts();
    auto locked = host.lock();
    if (!locked) return;
    for (const auto &existing : renderHosts_) {
        if (existing.lock().get() == locked.get()) return;
    }
    renderHosts_.append(host);
}

void MpvController::unregisterRenderHost(const MpvRenderHost *host) {
    renderHosts_.erase(
        std::remove_if(renderHosts_.begin(), renderHosts_.end(),
                       [host](const std::weak_ptr<MpvRenderHost> &w) {
                           auto locked = w.lock();
                           return !locked || locked.get() == host;
                       }),
        renderHosts_.end());
}

void MpvController::pruneRenderHosts() {
    renderHosts_.erase(
        std::remove_if(renderHosts_.begin(), renderHosts_.end(),
                       [](const std::weak_ptr<MpvRenderHost> &w) { return w.expired(); }),
        renderHosts_.end());
}

void MpvController::destroyMpv() {
    if (mpv_) {
        mpv_set_wakeup_callback(mpv_, nullptr, nullptr);
        mpv_terminate_destroy(mpv_);
        mpv_ = nullptr;
    }
}

void MpvController::onWakeup(void *ctx) {
    auto *self = static_cast<MpvController *>(ctx);
    QMetaObject::invokeMethod(self, &MpvController::drainEvents, Qt::QueuedConnection);
}

void MpvController::initMpv() {
    std::setlocale(LC_NUMERIC, "C");

    mpv_ = mpv_create();
    if (!mpv_) {
        qCCritical(relayMpv) << "mpv_create() returned null";
        emit backendError(QStringLiteral("Failed to create libmpv instance"));
        return;
    }

    mpv_request_log_messages(mpv_, "warn");
    applyResolvedConfig(true);

    const int rc = mpv_initialize(mpv_);
    if (rc < 0) {
        const QString err = QString::fromUtf8(mpv_error_string(rc));
        qCCritical(relayMpv) << "mpv_initialize() failed:" << err;
        mpv_terminate_destroy(mpv_);
        mpv_ = nullptr;
        emit backendError(QStringLiteral("Failed to initialize libmpv: %1").arg(err));
        return;
    }

    mpv_observe_property(mpv_, PropTimePos, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, PropDuration, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, PropPause, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(mpv_, PropPausedForCache, "paused-for-cache", MPV_FORMAT_FLAG);
    mpv_observe_property(mpv_, PropDemuxerCacheTime, "demuxer-cache-time", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, PropDemuxerCacheDuration, "demuxer-cache-duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, PropDemuxerCacheState, "demuxer-cache-state", MPV_FORMAT_NODE);
    mpv_observe_property(mpv_, PropVolume, "volume", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, PropMute, "mute", MPV_FORMAT_FLAG);
    mpv_observe_property(mpv_, PropSpeed, "speed", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, PropBrightness, "brightness", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, PropContrast, "contrast", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, PropGamma, "gamma", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, PropSaturation, "saturation", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, PropHue, "hue", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, PropSubPos, "sub-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, PropAudioDelay, "audio-delay", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, PropSubDelay, "sub-delay", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, PropSubVisibility, "sub-visibility", MPV_FORMAT_FLAG);
    mpv_observe_property(mpv_, PropTrackList, "track-list", MPV_FORMAT_NODE);
    mpv_observe_property(mpv_, PropChapterList, "chapter-list", MPV_FORMAT_NODE);

    mpv_set_wakeup_callback(mpv_, &MpvController::onWakeup, this);
    qCInfo(relayMpv) << "libmpv initialized (" << mpv_client_api_version() << ")";
}

void MpvController::applyResolvedConfig(bool initialSetup) {
    if (!mpv_) return;

    relay::core::MpvConfigMode mode = lastInitMode_;
    QString customPath = lastInitCustomPath_;
    relay::core::MpvUiOverrides overrides;

    if (config_) {
        if (initialSetup) {
            mode = config_->mpvConfigMode();
            customPath = config_->mpvCustomConfigPath();
        }
        overrides.hwdec = config_->mpvHwdec();
        overrides.volume = config_->mpvVolume();
        overrides.mute = config_->mpvMute();
        overrides.subLang = config_->mpvSubLang();
        overrides.audioLang = config_->mpvAudioLang();
        overrides.extraLines = config_->mpvExtraOptions();
    }

    const relay::core::MpvResolvedConfig resolved = relay::core::MpvConfigResolver::resolve(
        mode, relay::core::MpvConfigResolver::defaultSystemMpvDir(), customPath, overrides);

    if (initialSetup) {
        lastInitMode_ = mode;
        lastInitCustomPath_ = customPath;
    }
    resolvedConfig_ = resolved;
    configWarnings_ = resolved.warnings;
    if (!initialSetup && config_ &&
        (config_->mpvConfigMode() != lastInitMode_ ||
         config_->mpvCustomConfigPath() != lastInitCustomPath_)) {
        configWarnings_.append(
            QStringLiteral("mpv config mode or custom path change will take effect once playback stops."));
    }
    loadedConfigFiles_ = resolved.loadedFiles;
    effectiveConfigOptions_.clear();

    for (const auto &opt : resolved.options) {
        QVariantMap row;
        row.insert(QStringLiteral("key"), opt.key);
        row.insert(QStringLiteral("value"), opt.value);
        row.insert(QStringLiteral("source"), opt.source);
        effectiveConfigOptions_.append(row);

        if (!initialSetup && (opt.key == QLatin1String("vo") || opt.key == QLatin1String("osc") ||
                              opt.key == QLatin1String("osd-bar") || opt.key == QLatin1String("osd-level") ||
                              opt.key == QLatin1String("load-scripts") ||
                              opt.key == QLatin1String("input-default-bindings") ||
                              opt.key == QLatin1String("input-conf"))) {
            continue;
        }

        const QByteArray k = opt.key.toUtf8();
        const QByteArray v = opt.value.toUtf8();
        const int rc = initialSetup ? mpv_set_option_string(mpv_, k.constData(), v.constData())
                                    : mpv_set_property_string(mpv_, k.constData(), v.constData());
        if (rc < 0) {
            const QString warn = QStringLiteral("mpv rejected option '%1=%2': %3")
                                     .arg(opt.key, opt.value, QString::fromUtf8(mpv_error_string(rc)));
            configWarnings_.append(warn);
            qCWarning(relayMpv) << warn;
        }
    }

    if (osdTheme_.has_value()) {
        applyOsdThemeInternal();
    }

    emit configResolvedChanged();
}

void MpvController::applyOsdThemeInternal() {
    if (!handle() || !osdTheme_.has_value()) return;
    const OsdThemeState &st = *osdTheme_;
    const double dpr = std::max(1.0, st.devicePixelRatio);

    const auto normalizeColor = [](const QString &raw, const QString &fallback) {
        const QColor c = QColor::fromString(raw);
        return c.isValid() ? c.name(QColor::HexArgb).toUpper() : fallback;
    };

    if (!st.fontFamily.trimmed().isEmpty()) {
        setMpvPropertyString("osd-font", st.fontFamily.trimmed());
    }
    setMpvPropertyString("osd-scale-by-window", QStringLiteral("no"));
    setMpvPropertyString("osd-border-style", QStringLiteral("background-box"));
    setMpvPropertyString("osd-border-size", QString::number(qMax(4, qRound(6.0 * dpr))));
    setMpvPropertyString("osd-shadow-offset", QStringLiteral("0"));
    setMpvPropertyString("osd-font-size", QString::number(qMax(10, qRound(st.fontSize * dpr))));
    setMpvPropertyString("osd-color", normalizeColor(st.textColor, QStringLiteral("#FFFFFFFF")));
    setMpvPropertyString("osd-back-color", normalizeColor(st.bgColor, QStringLiteral("#E8141416")));
    setMpvPropertyString("osd-align-x", QStringLiteral("left"));
    setMpvPropertyString("osd-align-y", QStringLiteral("top"));
    setMpvPropertyString("osd-margin-x", QString::number(qMax(0, qRound(st.marginX * dpr))));
    setMpvPropertyString("osd-margin-y", QString::number(qMax(0, qRound(st.marginY * dpr))));
}

void MpvController::applyOsdTheme(const QString &fontFamily,
                                  const QString &textColor,
                                  const QString &bgColor,
                                  int fontSize,
                                  int marginX,
                                  int marginY,
                                  double devicePixelRatio) {
    osdTheme_ = OsdThemeState{
        fontFamily,
        textColor,
        bgColor,
        fontSize,
        marginX,
        marginY,
        devicePixelRatio > 0.0 ? devicePixelRatio : 1.0,
    };
    applyOsdThemeInternal();
}

void MpvController::reloadConfig() {
    if (pendingMpvRecreate_) {
        return;
    }

    const relay::core::MpvConfigMode nextMode =
        config_ ? config_->mpvConfigMode() : relay::core::MpvConfigMode::Builtin;
    const QString nextCustomPath = config_ ? config_->mpvCustomConfigPath() : QString();

    const bool initTimeChanged =
        (nextMode != lastInitMode_ || nextCustomPath != lastInitCustomPath_);
    bool isIdle = true;
    if (mpv_) {
        int idleFlag = 1;
        if (mpv_get_property(mpv_, "idle-active", MPV_FORMAT_FLAG, &idleFlag) >= 0) {
            isIdle = (idleFlag != 0);
        }
    }

    if (initTimeChanged && isIdle) {
        scheduleMpvRecreate();
        return;
    }

    applyResolvedConfig(false);
}

void MpvController::scheduleMpvRecreate() {
    pendingMpvRecreate_ = true;
    emit handleChanged();

    pruneRenderHosts();
    bool anyActiveRenderCtx = false;
    for (const auto &weakHost : renderHosts_) {
        if (auto host = weakHost.lock()) {
            if (host->prepareForMpvDestroy()) {
                anyActiveRenderCtx = true;
            }
        }
    }

    if (!anyActiveRenderCtx) {
        completeMpvRecreate();
    }
}

void MpvController::onRenderContextReleased() {
    if (!pendingMpvRecreate_) {
        return;
    }
    pruneRenderHosts();
    for (const auto &weakHost : renderHosts_) {
        if (auto host = weakHost.lock()) {
            if (host->hasActiveRenderContext()) {
                return;
            }
        }
    }
    completeMpvRecreate();
}

void MpvController::completeMpvRecreate() {
    pendingMpvRecreate_ = false;
    destroyMpv();
    aspectPresetIndex_ = 0;
    position_ = 0.0;
    duration_ = 0.0;
    emit aspectRatioChanged();
    emit positionChanged(0.0);
    emit durationChanged(0.0);

    initMpv();
    if (!mpv_) {
        pendingLoadStream_.reset();
        return;
    }

    pruneRenderHosts();
    for (const auto &weakHost : renderHosts_) {
        if (auto host = weakHost.lock()) {
            host->resumeAfterMpvRecreate();
        }
    }
    emit handleChanged();

    if (pendingLoadStream_.has_value()) {
        const PendingStream next = *pendingLoadStream_;
        pendingLoadStream_.reset();
        loadStream(next.url, next.startSeconds);
    }
}

void MpvController::setMpvPropertyString(const char *name, const QString &value) {
    mpv_handle *h = handle();
    if (!h) return;
    const QByteArray utf8 = value.toUtf8();
    const int rc = mpv_set_property_string(h, name, utf8.constData());
    if (rc < 0) {
        qCWarning(relayMpv) << "mpv_set_property_string(" << name << ") failed:" << mpv_error_string(rc);
    }
}

void MpvController::loadStream(const QString &url, double startSeconds) {
    if (pendingMpvRecreate_) {
        pendingLoadStream_ = PendingStream{url, startSeconds};
        return;
    }
    if (!mpv_) {
        emit backendError(QStringLiteral("libmpv is not initialized"));
        return;
    }

    position_ = 0.0;
    duration_ = 0.0;
    resetCacheState();
    emit positionChanged(0.0);
    emit durationChanged(0.0);

    const QString startStr =
        startSeconds > 0.0 ? QString::number(startSeconds, 'f', 1) : QStringLiteral("none");
    setMpvPropertyString("start", startStr);

    int unpauseFlag = 0;
    mpv_set_property(mpv_, "pause", MPV_FORMAT_FLAG, &unpauseFlag);

    const QByteArray urlUtf8 = url.toUtf8();
    const char *args[] = {"loadfile", urlUtf8.constData(), "replace", nullptr};
    const int rc = mpv_command_async(mpv_, 0, args);
    if (rc < 0) {
        emit backendError(QStringLiteral("Failed to load stream: %1")
                              .arg(QString::fromUtf8(mpv_error_string(rc))));
    }
}

void MpvController::play() {
    mpv_handle *h = handle();
    if (!h) return;
    int flag = 0;
    mpv_set_property_async(h, 0, "pause", MPV_FORMAT_FLAG, &flag);
}

void MpvController::pause() {
    mpv_handle *h = handle();
    if (!h) return;
    int flag = 1;
    mpv_set_property_async(h, 0, "pause", MPV_FORMAT_FLAG, &flag);
}

void MpvController::togglePause() {
    mpv_handle *h = handle();
    if (!h) return;
    const char *args[] = {"cycle", "pause", nullptr};
    mpv_command_async(h, 0, args);
}

void MpvController::stop() {
    pendingLoadStream_.reset();
    mpv_handle *h = handle();
    if (h) {
        const char *args[] = {"stop", nullptr};
        mpv_command_async(h, 0, args);
    }
    position_ = 0.0;
    duration_ = 0.0;
    buffering_ = false;
    resetCacheState();
    emit positionChanged(0.0);
    emit durationChanged(0.0);
    emit bufferingChanged(false);
}

void MpvController::seek(double seconds) {
    mpv_handle *h = handle();
    if (!h) return;
    const QByteArray posStr = QByteArray::number(std::max(0.0, seconds), 'f', 3);
    const char *args[] = {"seek", posStr.constData(), "absolute", nullptr};
    mpv_command_async(h, 0, args);
}

void MpvController::seekRelative(double deltaSeconds) {
    mpv_handle *h = handle();
    if (!h) return;
    const QByteArray deltaStr = QByteArray::number(deltaSeconds, 'f', 3);
    const char *args[] = {"seek", deltaStr.constData(), "relative", nullptr};
    mpv_command_async(h, 0, args);
}

void MpvController::setVolume(double vol) {
    const double clamped = std::clamp(vol, 0.0, 150.0);
    mpv_handle *h = handle();
    if (!h) return;
    double v = clamped;
    mpv_set_property_async(h, 0, "volume", MPV_FORMAT_DOUBLE, &v);
}

void MpvController::setMuted(bool muted) {
    mpv_handle *h = handle();
    if (!h) return;
    int flag = muted ? 1 : 0;
    mpv_set_property_async(h, 0, "mute", MPV_FORMAT_FLAG, &flag);
}

void MpvController::setSpeed(double speed) {
    const double clamped = std::clamp(speed, 0.25, 4.0);
    mpv_handle *h = handle();
    if (!h) return;
    double s = clamped;
    mpv_set_property_async(h, 0, "speed", MPV_FORMAT_DOUBLE, &s);
}

void MpvController::setBrightness(double brightness) {
    const double clamped = std::clamp(brightness, -100.0, 100.0);
    mpv_handle *h = handle();
    if (!h) return;
    double v = clamped;
    mpv_set_property_async(h, 0, "brightness", MPV_FORMAT_DOUBLE, &v);
}

void MpvController::setContrast(double contrast) {
    const double clamped = std::clamp(contrast, -100.0, 100.0);
    mpv_handle *h = handle();
    if (!h) return;
    double v = clamped;
    mpv_set_property_async(h, 0, "contrast", MPV_FORMAT_DOUBLE, &v);
}

void MpvController::setGamma(double gamma) {
    const double clamped = std::clamp(gamma, -100.0, 100.0);
    mpv_handle *h = handle();
    if (!h) return;
    double v = clamped;
    mpv_set_property_async(h, 0, "gamma", MPV_FORMAT_DOUBLE, &v);
}

void MpvController::setSaturation(double saturation) {
    const double clamped = std::clamp(saturation, -100.0, 100.0);
    mpv_handle *h = handle();
    if (!h) return;
    double v = clamped;
    mpv_set_property_async(h, 0, "saturation", MPV_FORMAT_DOUBLE, &v);
}

void MpvController::setHue(double hue) {
    const double clamped = std::clamp(hue, -100.0, 100.0);
    mpv_handle *h = handle();
    if (!h) return;
    double v = clamped;
    mpv_set_property_async(h, 0, "hue", MPV_FORMAT_DOUBLE, &v);
}

void MpvController::setSubPos(double subPos) {
    const double clamped = std::clamp(subPos, 0.0, 150.0);
    mpv_handle *h = handle();
    if (!h) return;
    double v = clamped;
    mpv_set_property_async(h, 0, "sub-pos", MPV_FORMAT_DOUBLE, &v);
}

void MpvController::resetVideoAdjustments() {
    setSpeed(1.0);
    setBrightness(0.0);
    setContrast(0.0);
    setGamma(0.0);
    setSaturation(0.0);
    setHue(0.0);
    setSubPos(100.0);
    setAudioDelay(0.0);
    setSubtitleDelay(0.0);
}

QString MpvController::aspectRatioLabel() const {
    static const char *const kLabels[] = {"Auto", "16:9", "21:9", "16:10", "4:3", "Fill"};
    return QString::fromLatin1(kLabels[std::clamp(aspectPresetIndex_, 0, 5)]);
}

void MpvController::cycleAspectRatio() {
    aspectPresetIndex_ = (aspectPresetIndex_ + 1) % 6;
    if (mpv_handle *h = handle()) {
        static const char *const kAspectOverrides[] = {"-2", "16:9", "21:9", "16:10", "4:3", "-2"};
        static constexpr double kPanscans[] = {0.0, 0.0, 0.0, 0.0, 0.0, 1.0};
        setMpvPropertyString("video-aspect-override", QString::fromLatin1(kAspectOverrides[aspectPresetIndex_]));
        double panscan = kPanscans[aspectPresetIndex_];
        mpv_set_property_async(h, 0, "panscan", MPV_FORMAT_DOUBLE, &panscan);
    }
    emit aspectRatioChanged();
}

QString MpvController::qtKeyToMpvKey(int qtKey, int qtModifiers, const QString &text) {
    return relay::core::KeybindUtils::qtEventToMpvKey(qtKey, qtModifiers, text);
}

bool MpvController::handleKeyInput(int qtKey, int qtModifiers, const QString &text) {
    mpv_handle *h = handle();
    if (!h) return false;
    const QString mpvKey = qtKeyToMpvKey(qtKey, qtModifiers, text);
    if (mpvKey.isEmpty()) return false;

    static const QSet<QString> kBlockedBuiltins = {
        QStringLiteral("q"),     QStringLiteral("Q"),
        QStringLiteral("ESC"),   QStringLiteral("Ctrl+c"),
        QStringLiteral("POWER"), QStringLiteral("CLOSE_WIN"),
    };
    if (kBlockedBuiltins.contains(mpvKey)) {
        return false;
    }

    const QByteArray keyUtf8 = mpvKey.toUtf8();
    const char *args[] = {"keypress", keyUtf8.constData(), nullptr};
    return mpv_command_async(h, 0, args) >= 0;
}

void MpvController::setAudioTrack(int id) {
    setMpvPropertyString("aid", id <= 0 ? QStringLiteral("no") : QString::number(id));
}

void MpvController::setSubtitleTrack(int id) {
    setMpvPropertyString("sid", id <= 0 ? QStringLiteral("no") : QString::number(id));
}

void MpvController::setAudioDelay(double seconds) {
    mpv_handle *h = handle();
    if (!h) return;
    double d = seconds;
    mpv_set_property_async(h, 0, "audio-delay", MPV_FORMAT_DOUBLE, &d);
}

void MpvController::setSubtitleDelay(double seconds) {
    mpv_handle *h = handle();
    if (!h) return;
    double d = seconds;
    mpv_set_property_async(h, 0, "sub-delay", MPV_FORMAT_DOUBLE, &d);
}

void MpvController::setSubVisible(bool visible) {
    mpv_handle *h = handle();
    if (!h) return;
    int flag = visible ? 1 : 0;
    mpv_set_property_async(h, 0, "sub-visibility", MPV_FORMAT_FLAG, &flag);
}

void MpvController::addExternalSubtitle(const QString &filePath,
                                        const QString &title,
                                        const QString &lang) {
    mpv_handle *h = handle();
    if (!h || filePath.isEmpty()) return;
    const QByteArray pathUtf8 = filePath.toUtf8();
    const QByteArray titleUtf8 = title.trimmed().toUtf8();
    const QByteArray langUtf8 = lang.trimmed().toUtf8();
    if (!langUtf8.isEmpty()) {
        const char *args[] = {
            "sub-add",
            pathUtf8.constData(),
            "select",
            titleUtf8.isEmpty() ? "" : titleUtf8.constData(),
            langUtf8.constData(),
            nullptr,
        };
        mpv_command_async(h, 0, args);
    } else if (!titleUtf8.isEmpty()) {
        const char *args[] = {
            "sub-add",
            pathUtf8.constData(),
            "select",
            titleUtf8.constData(),
            nullptr,
        };
        mpv_command_async(h, 0, args);
    } else {
        const char *args[] = {"sub-add", pathUtf8.constData(), "select", nullptr};
        mpv_command_async(h, 0, args);
    }
}

QVariantMap MpvController::captureScreenshot(const QString &filePath, bool includeSubtitles) {
    QVariantMap result;
    result.insert(QStringLiteral("ok"), false);

    mpv_handle *h = handle();
    if (!h) {
        result.insert(QStringLiteral("error"), QStringLiteral("libmpv is not initialized"));
        return result;
    }
    if (filePath.trimmed().isEmpty()) {
        result.insert(QStringLiteral("error"), QStringLiteral("Screenshot file path is empty"));
        return result;
    }

    const QFileInfo fi(filePath);
    const QString absPath = fi.absoluteFilePath();
    if (!QDir().mkpath(fi.absolutePath())) {
        result.insert(QStringLiteral("error"),
                      QStringLiteral("Failed to create screenshot directory: %1").arg(fi.absolutePath()));
        return result;
    }

    const QByteArray pathUtf8 = absPath.toUtf8();
    const char *mode = includeSubtitles ? "subtitles" : "video";
    const char *args[] = {"screenshot-to-file", pathUtf8.constData(), mode, nullptr};
    const int rc = mpv_command(h, args);
    if (rc < 0) {
        result.insert(QStringLiteral("error"), QString::fromUtf8(mpv_error_string(rc)));
        return result;
    }

    const QFileInfo written(absPath);
    if (!written.exists() || written.size() <= 0) {
        result.insert(QStringLiteral("error"), QStringLiteral("Screenshot file was not written"));
        return result;
    }

    result.insert(QStringLiteral("ok"), true);
    result.insert(QStringLiteral("path"), absPath);
    result.insert(QStringLiteral("fileUrl"), QUrl::fromLocalFile(absPath).toString());
    result.insert(QStringLiteral("error"), QString());
    return result;
}

void MpvController::drainEvents() {
    while (mpv_) {
        mpv_event *event = mpv_wait_event(mpv_, 0);
        if (!event || event->event_id == MPV_EVENT_NONE) {
            break;
        }

        switch (event->event_id) {
        case MPV_EVENT_LOG_MESSAGE: {
            const auto *msg = static_cast<mpv_event_log_message *>(event->data);
            if (msg && msg->text) {
                const QString text = QString::fromUtf8(msg->text).trimmed();
                if (msg->log_level <= MPV_LOG_LEVEL_WARN) {
                    qCWarning(relayMpv) << "[" << msg->prefix << "]" << text;
                } else {
                    qCDebug(relayMpv) << "[" << msg->prefix << "]" << text;
                }
            }
            break;
        }
        case MPV_EVENT_FILE_LOADED:
            emit mediaLoaded();
            break;
        case MPV_EVENT_SEEK:
            emit seekStarted();
            break;
        case MPV_EVENT_PLAYBACK_RESTART:
            emit playbackRestarted();
            break;
        case MPV_EVENT_END_FILE: {
            const auto *eof = static_cast<mpv_event_end_file *>(event->data);
            if (eof) {
                if (eof->reason == MPV_END_FILE_REASON_EOF) {
                    emit mediaEnded();
                } else if (eof->reason == MPV_END_FILE_REASON_ERROR) {
                    emit backendError(QString::fromUtf8(mpv_error_string(eof->error)));
                }
            }
            break;
        }
        case MPV_EVENT_PROPERTY_CHANGE:
        case MPV_EVENT_GET_PROPERTY_REPLY: {
            if (event->event_id == MPV_EVENT_GET_PROPERTY_REPLY && event->error < 0) {
                break;
            }
            const auto *prop = static_cast<mpv_event_property *>(event->data);
            if (prop) {
                handlePropertyChange(event->reply_userdata, prop->format, prop->data);
            }
            break;
        }
        case MPV_EVENT_SET_PROPERTY_REPLY:
        case MPV_EVENT_COMMAND_REPLY:
            if (event->error < 0) {
                qCWarning(relayMpv) << "Async mpv request failed:" << mpv_error_string(event->error);
            }
            break;
        default:
            break;
        }
    }
}

void MpvController::handlePropertyChange(quint64 userdata, int format, void *data) {
    if (!data && format != MPV_FORMAT_NONE) return;

    switch (userdata) {
    case PropTimePos:
        if (format == MPV_FORMAT_DOUBLE) {
            const double val = *static_cast<double *>(data);
            if (val != position_) {
                position_ = val;
                emit positionChanged(position_);
            }
        } else if (format == MPV_FORMAT_NONE && position_ != 0.0) {
            position_ = 0.0;
            emit positionChanged(0.0);
        }
        break;
    case PropDuration:
        if (format == MPV_FORMAT_DOUBLE) {
            const double val = *static_cast<double *>(data);
            if (val != duration_) {
                duration_ = val;
                emit durationChanged(duration_);
            }
        } else if (format == MPV_FORMAT_NONE && duration_ != 0.0) {
            duration_ = 0.0;
            emit durationChanged(0.0);
        }
        break;
    case PropPause:
        if (format == MPV_FORMAT_FLAG) {
            const bool val = *static_cast<int *>(data) != 0;
            if (val != paused_) {
                paused_ = val;
                emit pausedChanged(paused_);
            }
        }
        break;
    case PropPausedForCache:
        if (format == MPV_FORMAT_FLAG) {
            const bool val = *static_cast<int *>(data) != 0;
            if (val != buffering_) {
                buffering_ = val;
                emit bufferingChanged(buffering_);
            }
        }
        break;
    case PropDemuxerCacheTime:
        if (format == MPV_FORMAT_DOUBLE) {
            const double raw = *static_cast<double *>(data);
            const double val = std::isfinite(raw) ? std::max(0.0, raw) : 0.0;
            if ((val == 0.0) != (cachedEndTime_ == 0.0) || std::abs(val - cachedEndTime_) >= 0.25) {
                cachedEndTime_ = val;
                emit cacheChanged();
            }
        } else if (format == MPV_FORMAT_NONE && cachedEndTime_ != 0.0) {
            cachedEndTime_ = 0.0;
            emit cacheChanged();
        }
        break;
    case PropDemuxerCacheDuration:
        if (format == MPV_FORMAT_DOUBLE) {
            const double raw = *static_cast<double *>(data);
            const double val = std::isfinite(raw) ? std::max(0.0, raw) : 0.0;
            if ((val == 0.0) != (cachedDuration_ == 0.0) || std::abs(val - cachedDuration_) >= 0.25) {
                cachedDuration_ = val;
                emit cacheChanged();
            }
        } else if (format == MPV_FORMAT_NONE && cachedDuration_ != 0.0) {
            cachedDuration_ = 0.0;
            emit cacheChanged();
        }
        break;
    case PropDemuxerCacheState:
        if (format == MPV_FORMAT_NODE) {
            parseCacheState(data);
        } else if (format == MPV_FORMAT_NONE && !cachedRanges_.isEmpty()) {
            cachedRanges_.clear();
            emit cacheChanged();
        }
        break;
    case PropVolume:
        if (format == MPV_FORMAT_DOUBLE) {
            const double val = *static_cast<double *>(data);
            if (val != volume_) {
                volume_ = val;
                emit volumeChanged(volume_);
            }
        }
        break;
    case PropMute:
        if (format == MPV_FORMAT_FLAG) {
            const bool val = *static_cast<int *>(data) != 0;
            if (val != muted_) {
                muted_ = val;
                emit mutedChanged(muted_);
            }
        }
        break;
    case PropSpeed:
        if (format == MPV_FORMAT_DOUBLE) {
            const double val = *static_cast<double *>(data);
            if (val != speed_) {
                speed_ = val;
                emit speedChanged(speed_);
            }
        }
        break;
    case PropBrightness:
        if (format == MPV_FORMAT_DOUBLE) {
            const double val = *static_cast<double *>(data);
            if (val != brightness_) {
                brightness_ = val;
                emit brightnessChanged(brightness_);
            }
        }
        break;
    case PropContrast:
        if (format == MPV_FORMAT_DOUBLE) {
            const double val = *static_cast<double *>(data);
            if (val != contrast_) {
                contrast_ = val;
                emit contrastChanged(contrast_);
            }
        }
        break;
    case PropGamma:
        if (format == MPV_FORMAT_DOUBLE) {
            const double val = *static_cast<double *>(data);
            if (val != gamma_) {
                gamma_ = val;
                emit gammaChanged(gamma_);
            }
        }
        break;
    case PropSaturation:
        if (format == MPV_FORMAT_DOUBLE) {
            const double val = *static_cast<double *>(data);
            if (val != saturation_) {
                saturation_ = val;
                emit saturationChanged(saturation_);
            }
        }
        break;
    case PropHue:
        if (format == MPV_FORMAT_DOUBLE) {
            const double val = *static_cast<double *>(data);
            if (val != hue_) {
                hue_ = val;
                emit hueChanged(hue_);
            }
        }
        break;
    case PropSubPos:
        if (format == MPV_FORMAT_DOUBLE) {
            const double val = *static_cast<double *>(data);
            if (val != subPos_) {
                subPos_ = val;
                emit subPosChanged(subPos_);
            }
        }
        break;
    case PropAudioDelay:
        if (format == MPV_FORMAT_DOUBLE) {
            const double val = *static_cast<double *>(data);
            if (val != audioDelay_) {
                audioDelay_ = val;
                emit audioDelayChanged(audioDelay_);
            }
        }
        break;
    case PropSubDelay:
        if (format == MPV_FORMAT_DOUBLE) {
            const double val = *static_cast<double *>(data);
            if (val != subDelay_) {
                subDelay_ = val;
                emit subDelayChanged(subDelay_);
            }
        }
        break;
    case PropSubVisibility:
        if (format == MPV_FORMAT_FLAG) {
            const bool val = *static_cast<int *>(data) != 0;
            if (val != subVisible_) {
                subVisible_ = val;
                emit subVisibleChanged(subVisible_);
            }
        }
        break;
    case PropTrackList:
        if (format == MPV_FORMAT_NODE) {
            parseTrackList(data);
        } else if (format == MPV_FORMAT_NONE) {
            parseTrackList(nullptr);
        }
        break;
    case PropChapterList:
        if (format == MPV_FORMAT_NODE) {
            parseChapterList(data);
        } else if (format == MPV_FORMAT_NONE) {
            parseChapterList(nullptr);
        }
        break;
    default:
        break;
    }
}

void MpvController::parseTrackList(const void *mpvNodePtr) {
    const auto *node = static_cast<const mpv_node *>(mpvNodePtr);
    audioTracks_.clear();
    subtitleTracks_.clear();
    activeSubtitleTrack_ = 0;

    if (!node || node->format != MPV_FORMAT_NODE_ARRAY || !node->u.list) {
        emit tracksChanged();
        return;
    }

    const mpv_node_list *arr = node->u.list;
    for (int i = 0; i < arr->num; ++i) {
        const mpv_node &item = arr->values[i];
        if (item.format != MPV_FORMAT_NODE_MAP || !item.u.list) continue;
        const mpv_node_list *map = item.u.list;

        const QString type = mpvMapString(map, "type");
        if (type != QLatin1String("audio") && type != QLatin1String("sub")) continue;

        const int id = static_cast<int>(mpvMapInt64(map, "id"));
        const QString title = mpvMapString(map, "title");
        const QString lang = mpvMapString(map, "lang");
        const bool selected = mpvMapFlag(map, "selected");
        const bool isDefault = mpvMapFlag(map, "default");
        const bool external = mpvMapFlag(map, "external");

        QString label = title;
        if (!lang.isEmpty()) {
            label = label.isEmpty() ? lang.toUpper() : QStringLiteral("%1 (%2)").arg(label, lang.toUpper());
        }
        if (label.isEmpty()) {
            label = QStringLiteral("Track %1").arg(id);
        }

        QVariantMap entry;
        entry.insert(QStringLiteral("id"), id);
        entry.insert(QStringLiteral("type"), type);
        entry.insert(QStringLiteral("title"), title);
        entry.insert(QStringLiteral("lang"), lang);
        entry.insert(QStringLiteral("label"), label);
        entry.insert(QStringLiteral("selected"), selected);
        entry.insert(QStringLiteral("isDefault"), isDefault);
        entry.insert(QStringLiteral("external"), external);

        if (type == QLatin1String("audio")) {
            audioTracks_.append(entry);
        } else {
            subtitleTracks_.append(entry);
            if (selected) activeSubtitleTrack_ = id;
        }
    }
    emit tracksChanged();
}

void MpvController::parseChapterList(const void *mpvNodePtr) {
    const auto *node = static_cast<const mpv_node *>(mpvNodePtr);
    chapters_.clear();

    if (!node || node->format != MPV_FORMAT_NODE_ARRAY || !node->u.list) {
        emit chaptersChanged();
        return;
    }

    const mpv_node_list *arr = node->u.list;
    for (int i = 0; i < arr->num; ++i) {
        const mpv_node &item = arr->values[i];
        if (item.format != MPV_FORMAT_NODE_MAP || !item.u.list) continue;
        const mpv_node_list *map = item.u.list;

        QVariantMap entry;
        const QString title = mpvMapString(map, "title");
        entry.insert(QStringLiteral("title"),
                     title.isEmpty() ? QStringLiteral("Chapter %1").arg(i + 1) : title);
        entry.insert(QStringLiteral("time"), mpvMapDouble(map, "time"));
        chapters_.append(entry);
    }
    emit chaptersChanged();
}

void MpvController::resetCacheState() {
    const bool hadState = cachedEndTime_ != 0.0 || cachedDuration_ != 0.0 || !cachedRanges_.isEmpty();
    cachedEndTime_ = 0.0;
    cachedDuration_ = 0.0;
    cachedRanges_.clear();
    if (hadState) {
        emit cacheChanged();
    }
}

void MpvController::parseCacheState(const void *mpvNodePtr) {
    QVariantList nextRanges;
    const auto *node = static_cast<const mpv_node *>(mpvNodePtr);
    if (node && node->format == MPV_FORMAT_NODE_MAP && node->u.list) {
        const mpv_node_list *map = node->u.list;
        for (int i = 0; i < map->num; ++i) {
            if (!map->keys[i] || std::strcmp(map->keys[i], "seekable-ranges") != 0) continue;
            const mpv_node &rangesNode = map->values[i];
            if (rangesNode.format != MPV_FORMAT_NODE_ARRAY || !rangesNode.u.list) break;
            const mpv_node_list *arr = rangesNode.u.list;
            nextRanges.reserve(arr->num);
            for (int j = 0; j < arr->num; ++j) {
                const mpv_node &item = arr->values[j];
                if (item.format != MPV_FORMAT_NODE_MAP || !item.u.list) continue;
                const mpv_node_list *rMap = item.u.list;
                const double start = mpvMapDouble(rMap, "start", -1.0);
                const double end = mpvMapDouble(rMap, "end", -1.0);
                if (!std::isfinite(start) || !std::isfinite(end) || end <= start) continue;
                QVariantMap range;
                range.insert(QStringLiteral("start"), std::max(0.0, start));
                range.insert(QStringLiteral("end"), end);
                nextRanges.append(range);
            }
            break;
        }
    }

    bool changed = (nextRanges.size() != cachedRanges_.size());
    if (!changed) {
        for (int i = 0; i < nextRanges.size(); ++i) {
            const QVariantMap a = nextRanges.at(i).toMap();
            const QVariantMap b = cachedRanges_.at(i).toMap();
            if (std::abs(a.value(QStringLiteral("start")).toDouble() -
                         b.value(QStringLiteral("start")).toDouble()) >= 0.25 ||
                std::abs(a.value(QStringLiteral("end")).toDouble() -
                         b.value(QStringLiteral("end")).toDouble()) >= 0.25) {
                changed = true;
                break;
            }
        }
    }
    if (changed) {
        cachedRanges_ = std::move(nextRanges);
        emit cacheChanged();
    }
}

}
