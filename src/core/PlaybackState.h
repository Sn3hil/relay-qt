#pragma once

#include <QString>

#include <cmath>

namespace relay::core {

enum class PlaybackPhase {
    Idle,
    ResolvingLink,
    LoadingMedia,
    Playing,
    Paused,
    Buffering,
    Ended,
    Error
};

enum class MediaKind {
    Movie,
    TvEpisode,
    Other
};

struct PlaybackState {
    PlaybackPhase phase = PlaybackPhase::Idle;
    MediaKind mediaKind = MediaKind::Movie;
    int accountId = 0;
    int torrentId = 0;
    int fileId = 0;
    double positionSeconds = 0.0;
    double durationSeconds = 0.0;
    bool nextEpisodePrefetched = false;
    bool completedReported = false;
    QString errorMessage;
};

/// Follows Relay's resume threshold: resume from floor(pos) only when
/// !completed && pos > 0 && duration > 0 && pos < duration - 10; otherwise 0.
inline int computeResumeSeconds(double positionSeconds, double durationSeconds, bool completed) {
    if (completed || positionSeconds <= 0.0 || durationSeconds <= 0.0) {
        return 0;
    }
    if (positionSeconds >= durationSeconds - 10.0) {
        return 0;
    }
    return static_cast<int>(std::floor(positionSeconds));
}

inline QString formatStartTimeArg(int resumeSeconds) {
    return resumeSeconds > 0 ? QString::number(resumeSeconds) : QStringLiteral("00:00");
}

/// Relay marks items completed automatically once position reaches duration - 60s.
inline bool shouldMarkCompleted(double positionSeconds, double durationSeconds) {
    return durationSeconds > 0.0 && positionSeconds >= durationSeconds - 60.0;
}

/// Matches Aemond behavior: prefetch /api/next-episode during the last 40s of TV playback.
inline bool shouldPrefetchNextEpisode(MediaKind kind,
                                      double positionSeconds,
                                      double durationSeconds,
                                      bool alreadyPrefetched) {
    if (kind != MediaKind::TvEpisode || alreadyPrefetched || durationSeconds <= 0.0) {
        return false;
    }
    return (durationSeconds - positionSeconds) <= 40.0;
}

} // namespace relay::core
