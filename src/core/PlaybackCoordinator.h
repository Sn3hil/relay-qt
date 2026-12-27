#pragma once

#include "core/PlaybackState.h"
#include "core/PlayerBackend.h"
#include "core/RelayClient.h"
#include "core/RelayTypes.h"

#include <QObject>
#include <QString>
#include <QTimer>

#include <optional>

namespace relay::core {

struct PlayRequest {
    MediaKind kind = MediaKind::Movie;
    int accountId = 0;
    int torrentId = 0;
    int fileId = 0;
    QString title;
    QString filename;
    QString year;
    int tmdbId = 0;
    QString showTitle;
    int seasonNumber = 0;
    int episodeNumber = 0;
    QString episodeTitle;
    QString subtitle;
};

/// Orchestrates Relay playback lifecycle:
/// - Resolves /api/cdn-link + /api/progress in parallel
/// - Starts backend at computeResumeSeconds()
/// - Reports progress periodically, on pause, and on stop/end
/// - Prefetches /api/next-episode in the last 40s of TV playback
class PlaybackCoordinator final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ isActive NOTIFY stateChanged)
    Q_PROPERTY(bool loading READ isLoading NOTIFY stateChanged)
    Q_PROPERTY(QString currentTitle READ currentTitle NOTIFY mediaMetadataChanged)
    Q_PROPERTY(QString currentSubtitle READ currentSubtitle NOTIFY mediaMetadataChanged)
    Q_PROPERTY(QString currentFilename READ currentFilename NOTIFY mediaMetadataChanged)
    Q_PROPERTY(QString currentYear READ currentYear NOTIFY mediaMetadataChanged)
    Q_PROPERTY(int currentTmdbId READ currentTmdbId NOTIFY mediaMetadataChanged)
    Q_PROPERTY(QString currentStreamUrl READ currentStreamUrl NOTIFY mediaMetadataChanged)
    Q_PROPERTY(bool nextEpisodeReady READ hasNextEpisode NOTIFY nextEpisodeChanged)
    Q_PROPERTY(QString nextEpisodeLabel READ nextEpisodeLabel NOTIFY nextEpisodeChanged)

public:
    PlaybackCoordinator(RelayClient *client, PlayerBackend *backend, QObject *parent = nullptr);

    void setProgressReportIntervalMs(int ms);

    Q_INVOKABLE void startPlayback(const PlayRequest &request);
    Q_INVOKABLE void stopPlayback();
    Q_INVOKABLE void playNextEpisode();

    bool isActive() const;
    bool isLoading() const;
    PlaybackState state() const { return state_; }
    PlayRequest currentRequest() const { return currentRequest_; }
    QString currentTitle() const { return currentRequest_.title; }
    QString currentSubtitle() const { return currentRequest_.subtitle; }
    QString currentFilename() const { return currentRequest_.filename; }
    QString currentYear() const { return currentRequest_.year; }
    int currentTmdbId() const { return currentRequest_.tmdbId; }
    QString currentStreamUrl() const { return currentStreamUrl_; }
    bool hasNextEpisode() const { return prefetchedNext_.has_value() && prefetchedNext_->exists; }
    QString nextEpisodeLabel() const;
    bool isIdleInhibitRequested() const;

signals:
    void stateChanged();
    void mediaMetadataChanged();
    void nextEpisodeChanged();
    void idleInhibitChanged(bool inhibited);
    void playbackError(const QString &message);

private:
    void tryBeginStream();
    void flushProgress(bool forceCompleted = false);
    void setPhase(PlaybackPhase phase);
    void resetSessionFields();
    void startPrefetchNextEpisode();
    void loadNextEpisodeData(const NextEpisodeInfo &next);

    RelayClient *client_ = nullptr;
    PlayerBackend *backend_ = nullptr;
    QTimer progressTimer_;

    PlaybackState state_;
    PlayRequest currentRequest_;
    QString currentStreamUrl_;

    bool hasPendingCdn_ = false;
    bool hasPendingProgress_ = false;
    QString pendingUrl_;
    PlaybackProgress pendingProgress_;

    std::optional<NextEpisodeInfo> prefetchedNext_;
    bool prefetchInFlight_ = false;
    bool jumpToNextOnFetch_ = false;
    bool lastIdleInhibit_ = false;
    double lastReportedPosition_ = -1.0;
};

}
