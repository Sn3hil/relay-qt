#include "core/PlaybackCoordinator.h"
#include "core/Log.h"

#include <cmath>

namespace relay::core {

PlaybackCoordinator::PlaybackCoordinator(RelayClient *client,
                                         PlayerBackend *backend,
                                         QObject *parent)
    : QObject(parent)
    , client_(client)
    , backend_(backend) {
    progressTimer_.setInterval(10000);
    connect(&progressTimer_, &QTimer::timeout, this, [this]() {
        if (state_.phase == PlaybackPhase::Playing) {
            flushProgress(false);
        }
    });

    // RelayClient wiring
    connect(client_, &RelayClient::cdnLinkReady, this,
            [this](int accountId, int torrentId, int fileId, const QString &url) {
                if (state_.phase != PlaybackPhase::ResolvingLink ||
                    accountId != state_.accountId || torrentId != state_.torrentId ||
                    fileId != state_.fileId) {
                    return;
                }
                pendingUrl_ = url;
                hasPendingCdn_ = true;
                tryBeginStream();
            });

    connect(client_, &RelayClient::progressFetched, this,
            [this](int accountId, int torrentId, int fileId, const PlaybackProgress &progress) {
                if (state_.phase != PlaybackPhase::ResolvingLink ||
                    accountId != state_.accountId || torrentId != state_.torrentId ||
                    fileId != state_.fileId) {
                    return;
                }
                pendingProgress_ = progress;
                hasPendingProgress_ = true;
                tryBeginStream();
            });

    connect(client_, &RelayClient::nextEpisodeFetched, this,
            [this](int accountId, int torrentId, int fileId, const NextEpisodeInfo &next) {
                if (accountId != state_.accountId || torrentId != state_.torrentId ||
                    fileId != state_.fileId) {
                    return;
                }
                prefetchInFlight_ = false;
                if (next.exists) {
                    prefetchedNext_ = next;
                } else {
                    prefetchedNext_.reset();
                }
                emit nextEpisodeChanged();
                if (jumpToNextOnFetch_) {
                    jumpToNextOnFetch_ = false;
                    if (next.exists) {
                        progressTimer_.stop();
                        flushProgress(true);
                        loadNextEpisodeData(next);
                    }
                }
            });

    connect(client_, &RelayClient::requestFailed, this,
            [this](const QString &op, int, const QString &msg) {
                if (state_.phase == PlaybackPhase::ResolvingLink &&
                    (op == QLatin1String("requestCdnLink") || op == QLatin1String("fetchProgress"))) {
                    if (op == QLatin1String("fetchProgress")) {
                        // Non-fatal: fall back to starting from 00:00 if progress lookup failed.
                        qCWarning(relayApi) << "Progress lookup failed, starting from 0:" << msg;
                        pendingProgress_ = PlaybackProgress{};
                        hasPendingProgress_ = true;
                        tryBeginStream();
                        return;
                    }
                    state_.errorMessage = msg;
                    setPhase(PlaybackPhase::Error);
                    emit playbackError(msg);
                    return;
                }
                if (op == QLatin1String("fetchNextEpisode")) {
                    prefetchInFlight_ = false;
                    jumpToNextOnFetch_ = false;
                }
            });

    // PlayerBackend wiring
    connect(backend_, &PlayerBackend::mediaLoaded, this, [this]() {
        if (state_.phase == PlaybackPhase::LoadingMedia) {
            setPhase(backend_->isPaused() ? PlaybackPhase::Paused : PlaybackPhase::Playing);
            progressTimer_.start();
        }
    });

    connect(backend_, &PlayerBackend::positionChanged, this, [this](double pos) {
        if (!isActive()) return;
        state_.positionSeconds = pos;
        if (shouldPrefetchNextEpisode(state_.mediaKind, state_.positionSeconds, state_.durationSeconds,
                                      state_.nextEpisodePrefetched || prefetchInFlight_)) {
            startPrefetchNextEpisode();
        }
    });

    connect(backend_, &PlayerBackend::durationChanged, this, [this](double dur) {
        if (!isActive()) return;
        state_.durationSeconds = dur;
    });

    connect(backend_, &PlayerBackend::pausedChanged, this, [this](bool paused) {
        if (!isActive()) return;
        if (state_.phase == PlaybackPhase::Playing || state_.phase == PlaybackPhase::Paused ||
            state_.phase == PlaybackPhase::Buffering) {
            setPhase(paused ? PlaybackPhase::Paused : PlaybackPhase::Playing);
            if (paused) {
                flushProgress(false);
            }
        }
    });

    connect(backend_, &PlayerBackend::bufferingChanged, this, [this](bool buffering) {
        if (!isActive()) return;
        if (state_.phase == PlaybackPhase::Playing || state_.phase == PlaybackPhase::Buffering) {
            setPhase(buffering ? PlaybackPhase::Buffering : PlaybackPhase::Playing);
        }
    });

    connect(backend_, &PlayerBackend::mediaEnded, this, [this]() {
        if (!isActive()) return;
        progressTimer_.stop();
        flushProgress(true);
        if (hasNextEpisode()) {
            const NextEpisodeInfo next = *prefetchedNext_;
            loadNextEpisodeData(next);
            return;
        }
        setPhase(PlaybackPhase::Ended);
    });

    connect(backend_, &PlayerBackend::backendError, this, [this](const QString &msg) {
        if (!isActive()) return;
        progressTimer_.stop();
        state_.errorMessage = msg;
        setPhase(PlaybackPhase::Error);
        emit playbackError(msg);
    });
}

void PlaybackCoordinator::setProgressReportIntervalMs(int ms) {
    progressTimer_.setInterval(ms);
}

void PlaybackCoordinator::startPlayback(const PlayRequest &request) {
    if (isActive() && state_.phase != PlaybackPhase::ResolvingLink) {
        progressTimer_.stop();
        flushProgress(false);
        backend_->stop();
    }

    resetSessionFields();
    ++activeSessionToken_;

    currentRequest_ = request;
    state_.mediaKind = request.kind;
    state_.accountId = request.accountId;
    state_.torrentId = request.torrentId;
    state_.fileId = request.fileId;
    setPhase(PlaybackPhase::ResolvingLink);
    emit mediaMetadataChanged();

    client_->requestCdnLink(request.accountId, request.torrentId, request.fileId);
    client_->fetchProgress(request.accountId, request.torrentId, request.fileId);
}

void PlaybackCoordinator::stopPlayback() {
    if (!isActive()) return;
    progressTimer_.stop();
    flushProgress(false);
    backend_->stop();
    resetSessionFields();
    currentRequest_ = PlayRequest{};
    setPhase(PlaybackPhase::Idle);
    emit mediaMetadataChanged();
}

void PlaybackCoordinator::playNextEpisode() {
    if (!isActive()) return;
    if (hasNextEpisode()) {
        progressTimer_.stop();
        flushProgress(true);
        const NextEpisodeInfo next = *prefetchedNext_;
        loadNextEpisodeData(next);
        return;
    }

    if (state_.mediaKind == MediaKind::TvEpisode) {
        jumpToNextOnFetch_ = true;
        if (!prefetchInFlight_ && !state_.nextEpisodePrefetched) {
            startPrefetchNextEpisode();
        }
    }
}

bool PlaybackCoordinator::isActive() const {
    return state_.phase != PlaybackPhase::Idle && state_.phase != PlaybackPhase::Ended &&
           state_.phase != PlaybackPhase::Error;
}

bool PlaybackCoordinator::isLoading() const {
    return state_.phase == PlaybackPhase::ResolvingLink ||
           state_.phase == PlaybackPhase::LoadingMedia ||
           state_.phase == PlaybackPhase::Buffering;
}

QString PlaybackCoordinator::nextEpisodeLabel() const {
    if (!hasNextEpisode()) return {};
    const NextEpisodeInfo &n = *prefetchedNext_;
    QString base = QStringLiteral("S%1E%2")
                       .arg(n.seasonNumber, 2, 10, QLatin1Char('0'))
                       .arg(n.episodeNumber, 2, 10, QLatin1Char('0'));
    if (!n.episodeTitle.isEmpty()) {
        base += QStringLiteral(" · %1").arg(n.episodeTitle);
    }
    return base;
}

bool PlaybackCoordinator::isIdleInhibitRequested() const {
    return state_.phase == PlaybackPhase::Playing || state_.phase == PlaybackPhase::Buffering ||
           state_.phase == PlaybackPhase::LoadingMedia;
}

void PlaybackCoordinator::tryBeginStream() {
    if (!hasPendingCdn_ || !hasPendingProgress_ || state_.phase != PlaybackPhase::ResolvingLink) {
        return;
    }

    const int startSeconds = computeResumeSeconds(
        pendingProgress_.position, pendingProgress_.duration, pendingProgress_.completed);
    currentStreamUrl_ = pendingUrl_;
    lastReportedPosition_ = -1.0;

    setPhase(PlaybackPhase::LoadingMedia);
    emit mediaMetadataChanged();
    backend_->loadStream(currentStreamUrl_, static_cast<double>(startSeconds));
}

void PlaybackCoordinator::flushProgress(bool forceCompleted) {
    if (state_.accountId <= 0) return;

    const double pos = backend_->position() > 0.0 ? backend_->position() : state_.positionSeconds;
    const double dur = backend_->duration() > 0.0 ? backend_->duration() : state_.durationSeconds;
    const bool completed = forceCompleted || shouldMarkCompleted(pos, dur);

    if (state_.completedReported && completed) return;
    if (!forceCompleted && std::abs(pos - lastReportedPosition_) < 1.0 && !completed) {
        return;
    }

    lastReportedPosition_ = pos;
    if (completed) state_.completedReported = true;

    std::optional<double> optDur = dur > 0.0 ? std::optional<double>(dur) : std::nullopt;
    client_->reportProgress(state_.accountId, state_.torrentId, state_.fileId, pos, optDur, completed);
}

void PlaybackCoordinator::setPhase(PlaybackPhase phase) {
    if (state_.phase == phase) return;
    state_.phase = phase;
    emit stateChanged();

    const bool inhibit = isIdleInhibitRequested();
    if (inhibit != lastIdleInhibit_) {
        lastIdleInhibit_ = inhibit;
        emit idleInhibitChanged(inhibit);
    }
}

void PlaybackCoordinator::resetSessionFields() {
    const PlaybackPhase currentPhase = state_.phase;
    hasPendingCdn_ = false;
    hasPendingProgress_ = false;
    pendingUrl_.clear();
    pendingProgress_ = PlaybackProgress{};
    currentStreamUrl_.clear();
    prefetchedNext_.reset();
    prefetchInFlight_ = false;
    jumpToNextOnFetch_ = false;
    lastReportedPosition_ = -1.0;
    state_ = PlaybackState{};
    state_.phase = currentPhase;
    emit nextEpisodeChanged();
}

void PlaybackCoordinator::startPrefetchNextEpisode() {
    if (prefetchInFlight_ || state_.nextEpisodePrefetched || state_.mediaKind != MediaKind::TvEpisode) {
        return;
    }
    prefetchInFlight_ = true;
    state_.nextEpisodePrefetched = true;
    client_->fetchNextEpisode(state_.accountId, state_.torrentId, state_.fileId);
}

void PlaybackCoordinator::loadNextEpisodeData(const NextEpisodeInfo &next) {
    ++activeSessionToken_;
    currentRequest_.kind = MediaKind::TvEpisode;
    currentRequest_.accountId = next.accountId;
    currentRequest_.torrentId = next.torrentId;
    currentRequest_.fileId = next.fileId;
    currentRequest_.seasonNumber = next.seasonNumber;
    currentRequest_.episodeNumber = next.episodeNumber;
    currentRequest_.episodeTitle = next.episodeTitle;
    currentRequest_.subtitle =
        QStringLiteral("S%1E%2%3")
            .arg(next.seasonNumber, 2, 10, QLatin1Char('0'))
            .arg(next.episodeNumber, 2, 10, QLatin1Char('0'))
            .arg(next.episodeTitle.isEmpty() ? QString() : QStringLiteral(" · ") + next.episodeTitle);

    state_.accountId = next.accountId;
    state_.torrentId = next.torrentId;
    state_.fileId = next.fileId;
    state_.positionSeconds = 0.0;
    state_.durationSeconds = 0.0;
    state_.nextEpisodePrefetched = false;
    state_.completedReported = false;
    prefetchInFlight_ = false;
    prefetchedNext_.reset();
    lastReportedPosition_ = -1.0;
    currentStreamUrl_ = next.url;

    emit nextEpisodeChanged();
    emit mediaMetadataChanged();

    bool ok = false;
    const double startSec = next.startTime == QLatin1String("00:00") ? 0.0 : next.startTime.toDouble(&ok);
    setPhase(PlaybackPhase::LoadingMedia);
    backend_->loadStream(next.url, ok ? startSec : 0.0);
}

} // namespace relay::core
