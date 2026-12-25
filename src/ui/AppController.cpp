#include "ui/AppController.h"

#include <QEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QRandomGenerator>
#include <QUrl>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace relay::ui {
namespace {

QString inferQualityBadge(const QString &name) {
    const QString lower = name.toLower();
    if (lower.contains(QLatin1String("2160p")) || lower.contains(QLatin1String("4k")) ||
        lower.contains(QLatin1String("uhd"))) {
        return QStringLiteral("4K");
    }
    if (lower.contains(QLatin1String("1080p")) || lower.contains(QLatin1String("bluray")) ||
        lower.contains(QLatin1String("remux"))) {
        return QStringLiteral("FHD");
    }
    return QStringLiteral("HD");
}

template <typename T>
QVariantList serializeVersions(const QList<T> &versions) {
    QVariantList out;
    out.reserve(versions.size());
    for (const auto &v : versions) {
        QVariantMap entry;
        entry.insert(QStringLiteral("accountId"), v.accountId);
        entry.insert(QStringLiteral("torrentId"), v.torrentId);
        entry.insert(QStringLiteral("fileId"), v.fileId);
        entry.insert(QStringLiteral("label"), v.shortName.isEmpty() ? v.filename : v.shortName);
        entry.insert(QStringLiteral("filename"), v.filename);
        entry.insert(QStringLiteral("sizeFormatted"), v.sizeFormatted);
        entry.insert(QStringLiteral("qualityBadge"), inferQualityBadge(v.filename + QLatin1Char(' ') + v.shortName));
        entry.insert(QStringLiteral("percent"), v.percent);
        entry.insert(QStringLiteral("completed"), v.completed);
        out.append(entry);
    }
    return out;
}

template <typename T>
void shuffleList(QList<T> &list) {
    if (list.size() <= 1) return;
    std::shuffle(list.begin(), list.end(), *QRandomGenerator::global());
}

QVariantMap makeMovieSlideMap(const relay::core::MovieGroup &g) {
    const int percent = g.versions.isEmpty() ? 0 : g.versions.first().percent;
    return {
        {QStringLiteral("kind"), QStringLiteral("movie")},
        {QStringLiteral("groupKey"), g.groupKey},
        {QStringLiteral("title"), g.title},
        {QStringLiteral("subtitle"), g.year},
        {QStringLiteral("year"), g.year},
        {QStringLiteral("posterUrl"), g.posterUrl},
        {QStringLiteral("backdropUrl"), g.backdropUrl},
        {QStringLiteral("overview"), g.overview},
        {QStringLiteral("versionCount"), static_cast<int>(g.versions.size())},
        {QStringLiteral("percent"), percent},
    };
}

QVariantMap makeShowSlideMap(const relay::core::TvShowSummary &s) {
    return {
        {QStringLiteral("kind"), QStringLiteral("show")},
        {QStringLiteral("title"), s.showTitle},
        {QStringLiteral("showTitle"), s.showTitle},
        {QStringLiteral("subtitle"), s.startYear},
        {QStringLiteral("startYear"), s.startYear},
        {QStringLiteral("posterUrl"), s.posterUrl},
        {QStringLiteral("backdropUrl"), s.backdropUrl},
        {QStringLiteral("overview"), s.overview},
        {QStringLiteral("seasonCount"), s.seasonCount},
        {QStringLiteral("episodeCount"), s.episodeCount},
    };
}

}

AppController::AppController(relay::core::Config *config,
                             relay::core::AuthManager *auth,
                             relay::core::RelayClient *client,
                             relay::core::PlaybackCoordinator *playback,
                             relay::core::ThumbnailCache *thumbnailCache,
                             QObject *parent)
    : QObject(parent)
    , config_(config)
    , auth_(auth)
    , client_(client)
    , playback_(playback)
    , thumbnailCache_(thumbnailCache) {
    if (!thumbnailCache_) {
        thumbnailCache_ = new relay::core::ThumbnailCache(relay::core::ThumbnailCache::defaultThumbnailsDir(),
                                                          nullptr,
                                                          this);
    }

    toastTimer_.setSingleShot(true);
    toastTimer_.setInterval(4000);
    connect(&toastTimer_, &QTimer::timeout, this, &AppController::dismissToast);

    connect(auth_, &relay::core::AuthManager::authStateChanged, this, [this]() {
        if (auth_->isAuthenticated()) {
            refreshLibrary(false);
        } else {
            clearLibraryState();
        }
    });

    connect(auth_, &relay::core::AuthManager::errorOccurred, this, [this](const QString &msg) {
        if (!msg.isEmpty()) showToast(msg, QStringLiteral("error"));
    });

    connect(playback_, &relay::core::PlaybackCoordinator::playbackError, this, [this](const QString &msg) {
        showToast(msg, QStringLiteral("error"));
    });

    connect(playback_, &relay::core::PlaybackCoordinator::stateChanged, this, [this]() {
        const bool active = playback_->isActive();
        if (wasPlaybackActive_ && !active && auth_->isAuthenticated()) {
            client_->fetchContinueWatching();
        }
        wasPlaybackActive_ = active;
    });

    connect(client_, &relay::core::RelayClient::continueWatchingFetched, this,
            [this](const QList<relay::core::ContinueWatchingItem> &items, bool fromCache) {
                if (!fromCache || continueWatchingModel_.rowCount() != items.size()) {
                    if (!fromCache && !pendingLibraryOps_.isEmpty()) anyLibraryDiff_ = true;
                    continueWatchingModel_.setItems(items);
                }
                if (!emittingSnapshots_) {
                    completeLibraryOp(QStringLiteral("fetchContinueWatching"));
                }
            });

    connect(client_, &relay::core::RelayClient::moviesFetched, this,
            [this](const QList<relay::core::MovieItem> &items, bool fromCache) {
                if (!fromCache || !moviesLoaded_) {
                    if (!fromCache && !pendingLibraryOps_.isEmpty()) anyLibraryDiff_ = true;
                    moviesLoaded_ = true;
                    moviesModel_.setItems(items);
                    rebuildRandomCatalog();
                }
                if (!emittingSnapshots_) {
                    completeLibraryOp(QStringLiteral("fetchMovies"));
                }
            });

    connect(client_, &relay::core::RelayClient::tvShowsFetched, this,
            [this](const QList<relay::core::TvShowSummary> &shows, bool fromCache) {
                if (!fromCache || !tvShowsLoaded_) {
                    if (!fromCache && !pendingLibraryOps_.isEmpty()) anyLibraryDiff_ = true;
                    tvShowsLoaded_ = true;
                    tvShowsModel_.setShows(shows);
                    rebuildRandomCatalog();
                }
                if (!emittingSnapshots_) {
                    completeLibraryOp(QStringLiteral("fetchTvShows"));
                }
            });

    connect(client_, &relay::core::RelayClient::tvShowDetailsFetched, this,
            [this](const relay::core::TvShowDetails &details, bool) {
                if (selectedShowTitle_.isEmpty() ||
                    (!details.showTitle.isEmpty() &&
                     details.showTitle.compare(selectedShowTitle_, Qt::CaseInsensitive) != 0)) {
                    return;
                }
                selectedShowTitle_ = details.showTitle;
                selectedShowPosterUrl_ = details.posterUrl;
                selectedShowBackdropUrl_ = details.backdropUrl;
                selectedShowOverview_ = details.overview;
                episodesModel_.setShowDetails(details);

                selectedShowSeasons_.clear();
                for (int s : episodesModel_.availableSeasons()) {
                    selectedShowSeasons_.append(s);
                }
                emit selectedShowChanged();
            });

    connect(client_, &relay::core::RelayClient::requestFailed, this,
            [this](const QString &op, int, const QString &msg) {
                if (op == QLatin1String("fetchContinueWatching") ||
                    op == QLatin1String("fetchMovies") || op == QLatin1String("fetchTvShows")) {
                    completeLibraryOp(op);
                }
                if (op != QLatin1String("fetchProgress") && op != QLatin1String("requestCdnLink")) {
                    showToast(msg, QStringLiteral("error"));
                }
            });
}

void AppController::refreshLibrary(bool manual) {
    if (!auth_->isAuthenticated()) return;
    if (manual && manualRefreshInFlight_) return;
    manualRefreshInFlight_ = manual;
    anyLibraryDiff_ = false;

    emittingSnapshots_ = true;
    client_->emitCachedLibrarySnapshots();
    emittingSnapshots_ = false;

    pendingLibraryOps_ = {
        QStringLiteral("fetchContinueWatching"),
        QStringLiteral("fetchMovies"),
        QStringLiteral("fetchTvShows"),
    };
    emit loadingLibraryChanged();
    client_->fetchContinueWatching();
    client_->fetchMovies();
    client_->fetchTvShows();
}

void AppController::adjustUiScale(double delta) {
    if (!config_) return;
    const double raw = config_->uiScale() + delta;
    const double snapped = std::round(raw * 20.0) / 20.0;
    config_->setUiScale(snapped);
}

void AppController::resetUiScale() {
    if (!config_) return;
    config_->setUiScale(1.0);
}

bool AppController::eventFilter(QObject *watched, QEvent *event) {
    if (!config_) return QObject::eventFilter(watched, event);

    if (event->type() == QEvent::Wheel) {
        auto *we = static_cast<QWheelEvent *>(event);
        if (we->modifiers() & Qt::ControlModifier) {
            int delta = we->angleDelta().y();
            if (delta == 0) delta = we->angleDelta().x();
            if (delta == 0 && !we->pixelDelta().isNull()) {
                delta = (we->pixelDelta().y() != 0 ? we->pixelDelta().y() : we->pixelDelta().x()) * 4;
            }
            if (delta != 0) {
                wheelDeltaAccumulator_ += delta;
                while (wheelDeltaAccumulator_ >= 60.0) {
                    adjustUiScale(0.05);
                    wheelDeltaAccumulator_ -= 60.0;
                }
                while (wheelDeltaAccumulator_ <= -60.0) {
                    adjustUiScale(-0.05);
                    wheelDeltaAccumulator_ += 60.0;
                }
                we->accept();
                return true;
            }
        } else {
            wheelDeltaAccumulator_ = 0.0;
        }
    } else if (event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        const Qt::KeyboardModifiers mods = ke->modifiers();
        if ((mods & Qt::ControlModifier) && !(mods & Qt::AltModifier) && !(mods & Qt::MetaModifier)) {
            QObject *focusObj = QGuiApplication::focusObject();
            const bool inTextField = focusObj && (focusObj->inherits("QQuickTextInput") ||
                                                  focusObj->inherits("QQuickTextEdit"));
            if (!inTextField) {
                if (ke->key() == Qt::Key_Plus || ke->key() == Qt::Key_Equal) {
                    adjustUiScale(0.05);
                    ke->accept();
                    return true;
                }
                if (ke->key() == Qt::Key_Minus || ke->key() == Qt::Key_Underscore) {
                    adjustUiScale(-0.05);
                    ke->accept();
                    return true;
                }
                if (ke->key() == Qt::Key_0) {
                    resetUiScale();
                    ke->accept();
                    return true;
                }
            }
        }
    }
    return QObject::eventFilter(watched, event);
}

QString AppController::thumbnailSource(const QString &url,
                                       double cornerRadius,
                                       int targetWidth,
                                       int targetHeight) const {
    if (url.isEmpty()) return {};
    const bool isHttp = url.startsWith(QLatin1String("http://"), Qt::CaseInsensitive) ||
                        url.startsWith(QLatin1String("https://"), Qt::CaseInsensitive);
    const bool isLocal = url.startsWith(QLatin1String("file://"), Qt::CaseInsensitive);
    if (!isHttp && !(isLocal && cornerRadius > 0.0 && targetWidth > 0 && targetHeight > 0)) {
        return url;
    }

    const QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(url));
    if (cornerRadius > 0.0 && targetWidth > 0 && targetHeight > 0) {
        const int scaledW = qMax(32, targetWidth * 2);
        const int scaledH = qMax(32, targetHeight * 2);
        const double scaledR = cornerRadius * 2.0;
        return QStringLiteral("image://thumb/r=%1,w=%2,h=%3/%4")
            .arg(scaledR, 0, 'f', 1)
            .arg(scaledW)
            .arg(scaledH)
            .arg(encoded);
    }
    return QStringLiteral("image://thumb/") + encoded;
}

void AppController::openShowDetails(const QString &showTitle, const QString &startYear) {
    if (showTitle.isEmpty()) return;
    clearSelectedShow();
    selectedShowTitle_ = showTitle;
    selectedShowYear_ = startYear;
    emit selectedShowChanged();
    client_->fetchTvShowDetails(showTitle);
}

QVariantMap AppController::movieByKey(const QString &groupKey) const {
    return moviesModel_.getByGroupKey(groupKey);
}

QVariantList AppController::movieVersionsForKey(const QString &groupKey) const {
    return serializeVersions(moviesModel_.versionsForGroupKey(groupKey));
}

QVariantList AppController::episodeVersionsForRow(int row) const {
    return serializeVersions(episodesModel_.versionsForRow(row));
}

void AppController::playMovieVersion(int accountId,
                                     int torrentId,
                                     int fileId,
                                     const QString &title,
                                     const QString &year) {
    relay::core::PlayRequest req;
    req.kind = relay::core::MediaKind::Movie;
    req.accountId = accountId;
    req.torrentId = torrentId;
    req.fileId = fileId;
    req.title = title;
    req.subtitle = year;
    playback_->startPlayback(req);
}

void AppController::playEpisode(int accountId,
                                int torrentId,
                                int fileId,
                                const QString &showTitle,
                                int seasonNumber,
                                int episodeNumber,
                                const QString &episodeTitle) {
    relay::core::PlayRequest req;
    req.kind = relay::core::MediaKind::TvEpisode;
    req.accountId = accountId;
    req.torrentId = torrentId;
    req.fileId = fileId;
    req.title = showTitle;
    req.showTitle = showTitle;
    req.seasonNumber = seasonNumber;
    req.episodeNumber = episodeNumber;
    req.episodeTitle = episodeTitle;
    req.subtitle = QStringLiteral("S%1E%2%3")
                       .arg(seasonNumber, 2, 10, QLatin1Char('0'))
                       .arg(episodeNumber, 2, 10, QLatin1Char('0'))
                       .arg(episodeTitle.isEmpty() ? QString() : QStringLiteral(" · ") + episodeTitle);
    playback_->startPlayback(req);
}

void AppController::playContinueWatching(int accountId,
                                         int torrentId,
                                         int fileId,
                                         const QString &mediaType,
                                         const QString &title,
                                         const QString &showTitle,
                                         int seasonNumber,
                                         int episodeNumber,
                                         const QString &episodeTitle) {
    if (mediaType == QLatin1String("tv")) {
        playEpisode(accountId, torrentId, fileId,
                    showTitle.isEmpty() ? title : showTitle,
                    seasonNumber, episodeNumber, episodeTitle);
    } else if (mediaType == QLatin1String("movie")) {
        playMovieVersion(accountId, torrentId, fileId, title, QString());
    } else {
        relay::core::PlayRequest req;
        req.kind = relay::core::MediaKind::Other;
        req.accountId = accountId;
        req.torrentId = torrentId;
        req.fileId = fileId;
        req.title = title;
        playback_->startPlayback(req);
    }
}

void AppController::showToast(const QString &message, const QString &level) {
    toastMessage_ = message;
    toastLevel_ = level;
    toastVisible_ = !message.isEmpty();
    emit toastChanged();
    if (toastVisible_) {
        toastTimer_.start();
    } else {
        toastTimer_.stop();
    }
}

void AppController::dismissToast() {
    toastTimer_.stop();
    if (!toastVisible_) return;
    toastVisible_ = false;
    emit toastChanged();
}

QString AppController::formatDuration(double seconds) {
    if (seconds < 0.0 || std::isnan(seconds) || std::isinf(seconds)) {
        return QStringLiteral("00:00");
    }
    const qint64 total = static_cast<qint64>(std::floor(seconds));
    const qint64 hrs = total / 3600;
    const qint64 mins = (total % 3600) / 60;
    const qint64 secs = total % 60;
    if (hrs > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(hrs, 2, 10, QLatin1Char('0'))
            .arg(mins, 2, 10, QLatin1Char('0'))
            .arg(secs, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2").arg(mins, 2, 10, QLatin1Char('0')).arg(secs, 2, 10, QLatin1Char('0'));
}

QString AppController::localPathFromUrl(const QUrl &url) {
    if (!url.isValid()) return {};
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

void AppController::completeLibraryOp(const QString &op) {
    if (!pendingLibraryOps_.remove(op)) return;
    if (pendingLibraryOps_.isEmpty()) {
        emit loadingLibraryChanged();
        if (manualRefreshInFlight_) {
            manualRefreshInFlight_ = false;
            showToast(anyLibraryDiff_ ? QStringLiteral("Library updated")
                                      : QStringLiteral("Library is up to date"),
                      QStringLiteral("info"));
        }
    }
}

void AppController::clearSelectedShow() {
    selectedShowTitle_.clear();
    selectedShowPosterUrl_.clear();
    selectedShowBackdropUrl_.clear();
    selectedShowOverview_.clear();
    selectedShowYear_.clear();
    selectedShowSeasons_.clear();
    episodesModel_.setShowDetails(relay::core::TvShowDetails{});
}

void AppController::rebuildRandomCatalog() {
    QList<relay::core::MovieGroup> shuffledMovies = moviesModel_.allGroups();
    shuffleList(shuffledMovies);

    QList<relay::core::TvShowSummary> shuffledShows = tvShowsModel_.allShows();
    shuffleList(shuffledShows);

    homeMovies_.clear();
    homeMovies_.reserve(shuffledMovies.size());
    for (const auto &g : shuffledMovies) {
        homeMovies_.append(makeMovieSlideMap(g));
    }

    homeShows_.clear();
    homeShows_.reserve(shuffledShows.size());
    for (const auto &s : shuffledShows) {
        homeShows_.append(makeShowSlideMap(s));
    }

    auto pickFiveSlides = [](const QVariantList &source) {
        QVariantList withBackdrop;
        QVariantList withoutBackdrop;
        for (const QVariant &v : source) {
            const QVariantMap m = v.toMap();
            if (!m.value(QStringLiteral("backdropUrl")).toString().isEmpty()) {
                withBackdrop.append(m);
            } else {
                withoutBackdrop.append(m);
            }
        }
        QVariantList out;
        for (const QVariant &v : withBackdrop) {
            if (out.size() >= 5) break;
            out.append(v);
        }
        for (const QVariant &v : withoutBackdrop) {
            if (out.size() >= 5) break;
            out.append(v);
        }
        return out;
    };

    QVariantList movieHeroPool = homeMovies_;
    shuffleList(movieHeroPool);
    heroMovies_ = pickFiveSlides(movieHeroPool);

    QVariantList showHeroPool = homeShows_;
    shuffleList(showHeroPool);
    heroShows_ = pickFiveSlides(showHeroPool);

    QVariantList combined = heroMovies_ + heroShows_;
    shuffleList(combined);
    heroHome_ = pickFiveSlides(combined);

    emit homeAndHeroChanged();
}

void AppController::clearLibraryState() {
    pendingLibraryOps_.clear();
    manualRefreshInFlight_ = false;
    anyLibraryDiff_ = false;
    moviesLoaded_ = false;
    tvShowsLoaded_ = false;
    continueWatchingModel_.setItems({});
    moviesModel_.setItems({});
    tvShowsModel_.setShows({});
    clearSelectedShow();
    heroHome_.clear();
    heroMovies_.clear();
    heroShows_.clear();
    homeMovies_.clear();
    homeShows_.clear();
    emit selectedShowChanged();
    emit homeAndHeroChanged();
    emit loadingLibraryChanged();
}

}
