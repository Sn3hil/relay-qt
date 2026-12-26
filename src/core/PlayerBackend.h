#pragma once

#include <QObject>
#include <QString>

namespace relay::core {

/// Abstract player backend interface (implemented by MpvController in src/player/,
/// and mocked in unit tests without linking libmpv or Qt Quick).
class PlayerBackend : public QObject {
    Q_OBJECT

public:
    explicit PlayerBackend(QObject *parent = nullptr)
        : QObject(parent) {}
    ~PlayerBackend() override = default;

    virtual void loadStream(const QString &url, double startSeconds) = 0;
    virtual void play() = 0;
    virtual void pause() = 0;
    virtual void togglePause() = 0;
    virtual void stop() = 0;
    virtual void seek(double seconds) = 0;
    virtual void seekRelative(double deltaSeconds) = 0;

    virtual bool isPaused() const = 0;
    virtual bool isBuffering() const = 0;
    virtual double position() const = 0;
    virtual double duration() const = 0;

signals:
    void mediaLoaded();
    void positionChanged(double seconds);
    void durationChanged(double seconds);
    void pausedChanged(bool paused);
    void bufferingChanged(bool buffering);
    void seekStarted();
    void playbackRestarted();
    void mediaEnded();
    void backendError(const QString &message);
};

}
