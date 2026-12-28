#pragma once

#include "core/Config.h"
#include "core/MpvConfigResolver.h"
#include "core/PlayerBackend.h"

#include <QList>
#include <QPair>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <memory>
#include <optional>

struct mpv_handle;

namespace relay::player {

struct MpvRenderHost {
    virtual ~MpvRenderHost() = default;
    virtual bool hasActiveRenderContext() const = 0;
    virtual bool prepareForMpvDestroy() = 0;
    virtual void resumeAfterMpvRecreate() = 0;
};

/// Thread-safe event pumping via mpv_set_wakeup_callback -> Qt::QueuedConnection.
class MpvController final : public relay::core::PlayerBackend {
    Q_OBJECT
    Q_PROPERTY(bool paused READ isPaused NOTIFY pausedChanged)
    Q_PROPERTY(bool buffering READ isBuffering NOTIFY bufferingChanged)
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(double cachedEndTime READ cachedEndTime NOTIFY cacheChanged)
    Q_PROPERTY(double cachedDuration READ cachedDuration NOTIFY cacheChanged)
    Q_PROPERTY(QVariantList cachedRanges READ cachedRanges NOTIFY cacheChanged)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ isMuted WRITE setMuted NOTIFY mutedChanged)
    Q_PROPERTY(double speed READ speed WRITE setSpeed NOTIFY speedChanged)
    Q_PROPERTY(double brightness READ brightness WRITE setBrightness NOTIFY brightnessChanged)
    Q_PROPERTY(double contrast READ contrast WRITE setContrast NOTIFY contrastChanged)
    Q_PROPERTY(double gamma READ gamma WRITE setGamma NOTIFY gammaChanged)
    Q_PROPERTY(double saturation READ saturation WRITE setSaturation NOTIFY saturationChanged)
    Q_PROPERTY(double hue READ hue WRITE setHue NOTIFY hueChanged)
    Q_PROPERTY(double subPos READ subPos WRITE setSubPos NOTIFY subPosChanged)
    Q_PROPERTY(double audioDelay READ audioDelay WRITE setAudioDelay NOTIFY audioDelayChanged)
    Q_PROPERTY(double subDelay READ subDelay WRITE setSubtitleDelay NOTIFY subDelayChanged)
    Q_PROPERTY(bool subVisible READ isSubVisible WRITE setSubVisible NOTIFY subVisibleChanged)
    Q_PROPERTY(QVariantList audioTracks READ audioTracks NOTIFY tracksChanged)
    Q_PROPERTY(QVariantList subtitleTracks READ subtitleTracks NOTIFY tracksChanged)
    Q_PROPERTY(QVariantList chapters READ chapters NOTIFY chaptersChanged)
    Q_PROPERTY(int activeSubtitleTrack READ activeSubtitleTrack NOTIFY tracksChanged)
    Q_PROPERTY(QStringList configWarnings READ configWarnings NOTIFY configResolvedChanged)
    Q_PROPERTY(QStringList loadedConfigFiles READ loadedConfigFiles NOTIFY configResolvedChanged)
    Q_PROPERTY(QVariantList effectiveConfigOptions READ effectiveConfigOptions NOTIFY configResolvedChanged)
    Q_PROPERTY(QString aspectRatioLabel READ aspectRatioLabel NOTIFY aspectRatioChanged)

public:
    explicit MpvController(relay::core::Config *config, QObject *parent = nullptr);
    ~MpvController() override;

    mpv_handle *handle() const { return pendingMpvRecreate_ ? nullptr : mpv_; }

    void registerRenderHost(const std::weak_ptr<MpvRenderHost> &host);
    void unregisterRenderHost(const MpvRenderHost *host);

    void loadStream(const QString &url, double startSeconds) override;
    Q_INVOKABLE void play() override;
    Q_INVOKABLE void pause() override;
    Q_INVOKABLE void togglePause() override;
    Q_INVOKABLE void stop() override;
    Q_INVOKABLE void seek(double seconds) override;
    Q_INVOKABLE void seekRelative(double deltaSeconds) override;

    bool isPaused() const override { return paused_; }
    bool isBuffering() const override { return buffering_; }
    double position() const override { return position_; }
    double duration() const override { return duration_; }
    double cachedEndTime() const { return cachedEndTime_; }
    double cachedDuration() const { return cachedDuration_; }
    QVariantList cachedRanges() const { return cachedRanges_; }

    double volume() const { return volume_; }
    bool isMuted() const { return muted_; }
    double speed() const { return speed_; }
    double brightness() const { return brightness_; }
    double contrast() const { return contrast_; }
    double gamma() const { return gamma_; }
    double saturation() const { return saturation_; }
    double hue() const { return hue_; }
    double subPos() const { return subPos_; }
    double audioDelay() const { return audioDelay_; }
    double subDelay() const { return subDelay_; }
    bool isSubVisible() const { return subVisible_; }

    QVariantList audioTracks() const { return audioTracks_; }
    QVariantList subtitleTracks() const { return subtitleTracks_; }
    QVariantList chapters() const { return chapters_; }
    int activeSubtitleTrack() const { return activeSubtitleTrack_; }
    QStringList configWarnings() const { return configWarnings_; }
    QStringList loadedConfigFiles() const { return loadedConfigFiles_; }
    QVariantList effectiveConfigOptions() const { return effectiveConfigOptions_; }
    const relay::core::MpvResolvedConfig &resolvedConfig() const { return resolvedConfig_; }
    QString aspectRatioLabel() const;

    Q_INVOKABLE void setVolume(double vol);
    Q_INVOKABLE void setMuted(bool muted);
    Q_INVOKABLE void setSpeed(double speed);
    Q_INVOKABLE void setBrightness(double brightness);
    Q_INVOKABLE void setContrast(double contrast);
    Q_INVOKABLE void setGamma(double gamma);
    Q_INVOKABLE void setSaturation(double saturation);
    Q_INVOKABLE void setHue(double hue);
    Q_INVOKABLE void setSubPos(double subPos);
    Q_INVOKABLE void resetVideoAdjustments();
    Q_INVOKABLE void applyOsdTheme(const QString &fontFamily,
                                   const QString &textColor,
                                   const QString &bgColor,
                                   int fontSize,
                                   int marginX,
                                   int marginY,
                                   double devicePixelRatio = 1.0);
    Q_INVOKABLE void cycleAspectRatio();
    Q_INVOKABLE void setAudioTrack(int id);
    Q_INVOKABLE void setSubtitleTrack(int id);
    Q_INVOKABLE void setAudioDelay(double seconds);
    Q_INVOKABLE void setSubtitleDelay(double seconds);
    Q_INVOKABLE void setSubVisible(bool visible);
    Q_INVOKABLE void addExternalSubtitle(const QString &filePath,
                                         const QString &title = QString(),
                                         const QString &lang = QString());
    Q_INVOKABLE bool handleKeyInput(int qtKey, int qtModifiers, const QString &text = QString());
    Q_INVOKABLE void reloadConfig();

    Q_INVOKABLE QVariantMap captureScreenshot(const QString &filePath, bool includeSubtitles = true);

signals:
    void volumeChanged(double volume);
    void mutedChanged(bool muted);
    void speedChanged(double speed);
    void brightnessChanged(double brightness);
    void contrastChanged(double contrast);
    void gammaChanged(double gamma);
    void saturationChanged(double saturation);
    void hueChanged(double hue);
    void subPosChanged(double subPos);
    void audioDelayChanged(double seconds);
    void subDelayChanged(double seconds);
    void subVisibleChanged(bool visible);
    void tracksChanged();
    void chaptersChanged();
    void cacheChanged();
    void configResolvedChanged();
    void aspectRatioChanged();
    void handleChanged();

private slots:
    void drainEvents();
    void onRenderContextReleased();

private:
    struct PendingStream {
        QString url;
        double startSeconds = 0.0;
    };

    struct OsdThemeState {
        QString fontFamily;
        QString textColor;
        QString bgColor;
        int fontSize = 14;
        int marginX = 20;
        int marginY = 76;
        double devicePixelRatio = 1.0;
    };

    static void onWakeup(void *ctx);
    void initMpv();
    void destroyMpv();
    void scheduleMpvRecreate();
    void completeMpvRecreate();
    void pruneRenderHosts();
    void applyResolvedConfig(bool initialSetup);
    void applyOsdThemeInternal();
    static QString qtKeyToMpvKey(int qtKey, int qtModifiers, const QString &text);
    void setMpvPropertyString(const char *name, const QString &value);
    void handlePropertyChange(quint64 userdata, int format, void *data);
    void parseTrackList(const void *mpvNodePtr);
    void parseChapterList(const void *mpvNodePtr);
    void parseCacheState(const void *mpvNodePtr);
    void resetCacheState();

    relay::core::Config *config_ = nullptr;
    mpv_handle *mpv_ = nullptr;

    bool paused_ = true;
    bool buffering_ = false;
    double position_ = 0.0;
    double duration_ = 0.0;
    double cachedEndTime_ = 0.0;
    double cachedDuration_ = 0.0;
    QVariantList cachedRanges_;
    double volume_ = 100.0;
    bool muted_ = false;
    double speed_ = 1.0;
    double brightness_ = 0.0;
    double contrast_ = 0.0;
    double gamma_ = 0.0;
    double saturation_ = 0.0;
    double hue_ = 0.0;
    double subPos_ = 100.0;
    double audioDelay_ = 0.0;
    double subDelay_ = 0.0;
    bool subVisible_ = true;
    std::optional<OsdThemeState> osdTheme_;

    QVariantList audioTracks_;
    QVariantList subtitleTracks_;
    QVariantList chapters_;
    int activeSubtitleTrack_ = 0;

    QStringList configWarnings_;
    QStringList loadedConfigFiles_;
    relay::core::MpvResolvedConfig resolvedConfig_;
    QVariantList effectiveConfigOptions_;
    int aspectPresetIndex_ = 0;
    relay::core::MpvConfigMode lastInitMode_ = relay::core::MpvConfigMode::Builtin;
    QString lastInitCustomPath_;
    QList<std::weak_ptr<MpvRenderHost>> renderHosts_;
    bool pendingMpvRecreate_ = false;
    std::optional<PendingStream> pendingLoadStream_;
};

}
