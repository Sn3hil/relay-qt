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
                if (!isActive() || accountId != state_.accountId || torrentId != state_.torrentId ||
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

    connect(client_, &RelayClient::playbackRequestFailed, this,
            [this](const QString &op, int accountId, int torrentId, int fileId, int, const QString &msg) {
                if (accountId != state_.accountId || torrentId != state_.torrentId ||
                    fileId != state_.fileId) {
                    return;
                }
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
                    setPhase(PlaybackPhase::Error);
                    emit playbackError(msg);
                    return;
                }
                if (op == QLatin1String("fetchNextEpisode")) {
                    prefetchInFlight_ = false;
                    jumpToNextOnFetch_ = false;
                    state_.nextEpisodePrefetched = false;
                }
            });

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
        jumpToNextOnFetch_ = false;
        flushProgress(true);
        if (hasNextEpisode()) {
            const NextEpisodeInfo next = *prefetchedNext_;
            loadNextEpisodeData(next);
            return;
        }
        backend_->stop();
        setPhase(PlaybackPhase::Ended);
    });

    connect(backend_, &PlayerBackend::backendError, this, [this](const QString &msg) {
        if (!isActive()) return;
        progressTimer_.stop();
        jumpToNextOnFetch_ = false;
        prefetchInFlight_ = false;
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
        if (state_.phase != PlaybackPhase::LoadingMedia) {
            flushProgress(false);
        }
        backend_->stop();
    }

    resetSessionFields();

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
    if (state_.phase != PlaybackPhase::ResolvingLink && state_.phase != PlaybackPhase::LoadingMedia) {
        flushProgress(false);
    }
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

    const double backendPos = backend_->position();
    const double backendDur = backend_->duration();
    const double pos = (std::isfinite(backendPos) && backendPos > 0.0) ? backendPos : state_.positionSeconds;
    const double dur = (std::isfinite(backendDur) && backendDur > 0.0) ? backendDur : state_.durationSeconds;
    if (!std::isfinite(pos) || pos < 0.0 || !std::isfinite(dur) || dur < 0.0) return;
    const bool completed = forceCompleted || shouldMarkCompleted(pos, dur);

    if (state_.completedReported && completed) return;
    if (!completed && state_.completedReported) {
        state_.completedReported = false;
    }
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
    if (next.url.trimmed().isEmpty()) {
        setPhase(PlaybackPhase::Error);
        emit playbackError(QStringLiteral("Next episode is missing a stream URL."));
        return;
    }
    currentRequest_.kind = MediaKind::TvEpisode;
    currentRequest_.accountId = next.accountId;
    currentRequest_.torrentId = next.torrentId;
    currentRequest_.fileId = next.fileId;
    currentRequest_.filename = next.filename;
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

    double startSec = 0.0;
    const QString st = next.startTime.trimmed();
    if (st.contains(QLatin1Char(':'))) {
        const QStringList parts = st.split(QLatin1Char(':'));
        bool valid = (parts.size() == 2 || parts.size() == 3);
        double accum = 0.0;
        for (const QString &p : parts) {
            bool okPart = false;
            const int v = p.toInt(&okPart);
            if (!okPart || v < 0) {
                valid = false;
                break;
            }
            accum = accum * 60.0 + v;
        }
        if (valid) startSec = accum;
    } else {
        bool ok = false;
        const double parsed = st.toDouble(&ok);
        if (ok && std::isfinite(parsed) && parsed > 0.0) {
            startSec = parsed;
        }
    }
    setPhase(PlaybackPhase::LoadingMedia);
    backend_->loadStream(next.url, startSec);
}

}
