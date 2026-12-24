#pragma once

#include "core/Config.h"
#include "core/MpvConfigResolver.h"
#include "core/PlayerBackend.h"

#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

struct mpv_handle;

namespace relay::player {

/// libmpv-backed implementation of PlayerBackend.
/// Thread-safe event pumping via mpv_set_wakeup_callback -> Qt::QueuedConnection.
class MpvController final : public relay::core::PlayerBackend {
    Q_OBJECT
    Q_PROPERTY(bool paused READ isPaused NOTIFY pausedChanged)
    Q_PROPERTY(bool buffering READ isBuffering NOTIFY bufferingChanged)
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ isMuted WRITE setMuted NOTIFY mutedChanged)
    Q_PROPERTY(double speed READ speed WRITE setSpeed NOTIFY speedChanged)
    Q_PROPERTY(double audioDelay READ audioDelay WRITE setAudioDelay NOTIFY audioDelayChanged)
    Q_PROPERTY(double subDelay READ subDelay WRITE setSubtitleDelay NOTIFY subDelayChanged)
    Q_PROPERTY(bool subVisible READ isSubVisible WRITE setSubVisible NOTIFY subVisibleChanged)
    Q_PROPERTY(QVariantList audioTracks READ audioTracks NOTIFY tracksChanged)
    Q_PROPERTY(QVariantList subtitleTracks READ subtitleTracks NOTIFY tracksChanged)
    Q_PROPERTY(QVariantList chapters READ chapters NOTIFY chaptersChanged)
    Q_PROPERTY(int activeAudioTrack READ activeAudioTrack NOTIFY tracksChanged)
    Q_PROPERTY(int activeSubtitleTrack READ activeSubtitleTrack NOTIFY tracksChanged)
    Q_PROPERTY(QStringList configWarnings READ configWarnings NOTIFY configResolvedChanged)
    Q_PROPERTY(QStringList loadedConfigFiles READ loadedConfigFiles NOTIFY configResolvedChanged)
    Q_PROPERTY(QVariantList effectiveConfigOptions READ effectiveConfigOptions NOTIFY configResolvedChanged)
    Q_PROPERTY(QString aspectRatioLabel READ aspectRatioLabel NOTIFY aspectRatioChanged)

public:
    explicit MpvController(relay::core::Config *config, QObject *parent = nullptr);
    ~MpvController() override;

    mpv_handle *handle() const { return mpv_; }

    // PlayerBackend interface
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

    double volume() const { return volume_; }
    bool isMuted() const { return muted_; }
    double speed() const { return speed_; }
    double audioDelay() const { return audioDelay_; }
    double subDelay() const { return subDelay_; }
    bool isSubVisible() const { return subVisible_; }

    QVariantList audioTracks() const { return audioTracks_; }
    QVariantList subtitleTracks() const { return subtitleTracks_; }
    QVariantList chapters() const { return chapters_; }
    int activeAudioTrack() const { return activeAudioTrack_; }
    int activeSubtitleTrack() const { return activeSubtitleTrack_; }
    QStringList configWarnings() const { return configWarnings_; }
    QStringList loadedConfigFiles() const { return loadedConfigFiles_; }
    QVariantList effectiveConfigOptions() const { return effectiveConfigOptions_; }
    QString aspectRatioLabel() const;

    Q_INVOKABLE void setVolume(double vol);
    Q_INVOKABLE void setMuted(bool muted);
    Q_INVOKABLE void setSpeed(double speed);
    Q_INVOKABLE void cycleAspectRatio();
    Q_INVOKABLE void setAudioTrack(int id);
    Q_INVOKABLE void setSubtitleTrack(int id);
    Q_INVOKABLE void setAudioDelay(double seconds);
    Q_INVOKABLE void setSubtitleDelay(double seconds);
    Q_INVOKABLE void setSubVisible(bool visible);
    Q_INVOKABLE void addExternalSubtitle(const QString &filePath);
    Q_INVOKABLE bool hasExplicitInputBinding(int qtKey, int qtModifiers, const QString &text = QString()) const;
    Q_INVOKABLE bool handleKeyInput(int qtKey, int qtModifiers, const QString &text = QString());
    Q_INVOKABLE void reloadConfig();

    /// Captures a screenshot of the active frame to filePath (for plugin bridge & user shortcuts).
    Q_INVOKABLE QVariantMap captureScreenshot(const QString &filePath, bool includeSubtitles = true);

signals:
    void volumeChanged(double volume);
    void mutedChanged(bool muted);
    void speedChanged(double speed);
    void audioDelayChanged(double seconds);
    void subDelayChanged(double seconds);
    void subVisibleChanged(bool visible);
    void tracksChanged();
    void chaptersChanged();
    void configResolvedChanged();
    void aspectRatioChanged();

private slots:
    void drainEvents();

private:
    static void onWakeup(void *ctx);
    void initMpv();
    void destroyMpv();
    void applyResolvedConfig(bool initialSetup);
    static QString qtKeyToMpvKey(int qtKey, int qtModifiers, const QString &text);
    void setMpvPropertyString(const char *name, const QString &value);
    void handlePropertyChange(quint64 userdata, int format, void *data);
    void parseTrackList(const void *mpvNodePtr);
    void parseChapterList(const void *mpvNodePtr);

    relay::core::Config *config_ = nullptr;
    mpv_handle *mpv_ = nullptr;

    bool paused_ = true;
    bool buffering_ = false;
    double position_ = 0.0;
    double duration_ = 0.0;
    double volume_ = 100.0;
    bool muted_ = false;
    double speed_ = 1.0;
    double audioDelay_ = 0.0;
    double subDelay_ = 0.0;
    bool subVisible_ = true;

    QVariantList audioTracks_;
    QVariantList subtitleTracks_;
    QVariantList chapters_;
    int activeAudioTrack_ = 0;
    int activeSubtitleTrack_ = 0;

    QStringList configWarnings_;
    QStringList loadedConfigFiles_;
    QSet<QString> inputBindings_;
    QVariantList effectiveConfigOptions_;
    int aspectPresetIndex_ = 0;
    relay::core::MpvConfigMode lastInitMode_ = relay::core::MpvConfigMode::Builtin;
    QString lastInitCustomPath_;
};

} // namespace relay::player
