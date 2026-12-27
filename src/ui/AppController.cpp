#include "ui/AppController.h"
#include "player/MpvController.h"

#include <QEvent>
#include <QGuiApplication>
#include <QImageReader>
#include <QKeyEvent>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QRandomGenerator>
#include <QRunnable>
#include <QThreadPool>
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

struct AppController::HeroExtractorState {
    QMutex mutex;
    AppController *owner = nullptr;
};

AppController::AppController(relay::core::Config *config,
                             relay::core::AuthManager *auth,
                             relay::core::RelayClient *client,
                             relay::core::PlaybackCoordinator *playback,
                             relay::core::ThumbnailCache *thumbnailCache,
                             QObject *parent)
    : QObject(parent)
    , heroExtractorState_(std::make_shared<HeroExtractorState>())
    , config_(config)
    , auth_(auth)
    , client_(client)
    , playback_(playback)
    , thumbnailCache_(thumbnailCache) {
    heroExtractorState_->owner = this;
    if (!thumbnailCache_) {
        thumbnailCache_ = new relay::core::ThumbnailCache(relay::core::ThumbnailCache::defaultThumbnailsDir(),
                                                          nullptr,
                                                          this);
    }

    if (config_) {
        connect(config_, &relay::core::Config::dynamicBannerColorsChanged, this, [this]() {
            if (!config_->dynamicBannerColors()) {
                if (hasHeroBannerAccent_) {
                    hasHeroBannerAccent_ = false;
                    emit heroBannerAccentChanged();
                }
            } else if (!activeHeroAccentUrl_.isEmpty()) {
                updateHeroBannerAccentUrl(activeHeroAccentUrl_);
            }
        });
    }

    connect(thumbnailCache_, &relay::core::ThumbnailCache::thumbnailReady, this,
            [this](quint64 requestId, bool ok, const QString &localPath, const QString &) {
                if (!pendingHeroThumbRequests_.contains(requestId)) return;
                const auto entry = pendingHeroThumbRequests_.take(requestId);
                if (!ok || localPath.isEmpty()) {
                    inFlightHeroExtractions_.remove(entry.first);
                    return;
                }
                decodeHeroAccentFile(entry.first, localPath, entry.second);
            });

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

void AppController::setMpvController(relay::player::MpvController *mpv) {
    mpvController_ = mpv;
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
    req.year = year;
    req.subtitle = year;

    for (const auto &group : moviesModel_.allGroups()) {
        for (const auto &ver : group.versions) {
            if (ver.accountId == accountId && ver.torrentId == torrentId && ver.fileId == fileId) {
                req.filename = ver.filename;
                if (req.year.isEmpty()) req.year = ver.year;
                req.tmdbId = ver.tmdbId > 0 ? ver.tmdbId : group.tmdbId;
                break;
            }
        }
        if (!req.filename.isEmpty()) break;
    }
    if (req.filename.isEmpty() || req.year.isEmpty()) {
        for (const auto &cw : continueWatchingModel_.items()) {
            if (cw.accountId == accountId && cw.torrentId == torrentId && cw.fileId == fileId) {
                if (req.filename.isEmpty()) req.filename = cw.filename;
                if (req.year.isEmpty()) req.year = cw.year;
                break;
            }
        }
    }
    if (req.subtitle.isEmpty() && !req.year.isEmpty()) {
        req.subtitle = req.year;
    }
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

    const auto &details = episodesModel_.showDetails();
    if (details.tmdbId > 0 && details.showTitle.compare(showTitle, Qt::CaseInsensitive) == 0) {
        req.tmdbId = details.tmdbId;
    }
    for (const auto &season : details.seasons) {
        for (const auto &ep : season.episodes) {
            if (ep.accountId == accountId && ep.torrentId == torrentId && ep.fileId == fileId) {
                req.filename = ep.filename;
                break;
            }
        }
        if (!req.filename.isEmpty()) break;
    }
    for (const auto &show : tvShowsModel_.allShows()) {
        if (show.showTitle.compare(showTitle, Qt::CaseInsensitive) == 0) {
            if (req.tmdbId == 0 && show.tmdbId > 0) req.tmdbId = show.tmdbId;
            if (req.year.isEmpty() && !show.startYear.isEmpty()) req.year = show.startYear;
            break;
        }
    }
    if (req.filename.isEmpty() || req.year.isEmpty()) {
        for (const auto &cw : continueWatchingModel_.items()) {
            if (cw.accountId == accountId && cw.torrentId == torrentId && cw.fileId == fileId) {
                if (req.filename.isEmpty()) req.filename = cw.filename;
                if (req.year.isEmpty()) req.year = cw.year;
                break;
            }
        }
    }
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
        QString cwYear;
        for (const auto &cw : continueWatchingModel_.items()) {
            if (cw.accountId == accountId && cw.torrentId == torrentId && cw.fileId == fileId) {
                cwYear = cw.year;
                break;
            }
        }
        playMovieVersion(accountId, torrentId, fileId, title, cwYear);
    } else {
        relay::core::PlayRequest req;
        req.kind = relay::core::MediaKind::Other;
        req.accountId = accountId;
        req.torrentId = torrentId;
        req.fileId = fileId;
        req.title = title;
        for (const auto &cw : continueWatchingModel_.items()) {
            if (cw.accountId == accountId && cw.torrentId == torrentId && cw.fileId == fileId) {
                req.filename = cw.filename;
                req.year = cw.year;
                break;
            }
        }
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

AppController::~AppController() {
    if (heroExtractorState_) {
        QMutexLocker locker(&heroExtractorState_->mutex);
        heroExtractorState_->owner = nullptr;
    }
}

QColor AppController::extractAccentFromImage(const QImage &src) {
    if (src.isNull()) return {};
    const QImage scaled = src.scaled(48, 27, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                              .convertToFormat(QImage::Format_RGBA8888);
    if (scaled.isNull()) return {};

    constexpr int kBinCount = 24;
    double binWeights[kBinCount]{};
    double binSin[kBinCount]{};
    double binCos[kBinCount]{};
    double binSat[kBinCount]{};

    constexpr double kPi = 3.14159265358979323846;
    constexpr double kDegToRad = kPi / 180.0;
    constexpr double kRadToDeg = 180.0 / kPi;

    for (int y = 0; y < scaled.height(); ++y) {
        const uchar *row = scaled.constScanLine(y);
        for (int x = 0; x < scaled.width(); ++x) {
            const uchar r = row[x * 4 + 0];
            const uchar g = row[x * 4 + 1];
            const uchar b = row[x * 4 + 2];
            const uchar a = row[x * 4 + 3];
            if (a < 128) continue;

            const double rn = r / 255.0;
            const double gn = g / 255.0;
            const double bn = b / 255.0;
            const double maxC = std::max({rn, gn, bn});
            const double minC = std::min({rn, gn, bn});
            const double l = (maxC + minC) * 0.5;
            if (maxC == minC || l < 0.08 || l > 0.92) continue;

            const double d = maxC - minC;
            const double s = l > 0.5 ? d / (2.0 - maxC - minC) : d / (maxC + minC);
            if (s < 0.12) continue;

            double h = 0.0;
            if (maxC == rn) {
                h = (gn - bn) / d + (gn < bn ? 6.0 : 0.0);
            } else if (maxC == gn) {
                h = (bn - rn) / d + 2.0;
            } else {
                h = (rn - gn) / d + 4.0;
            }
            h *= 60.0;

            const double lightFactor = 1.0 - std::abs(l - 0.5) * 1.4;
            const double weight = s * s * std::max(0.15, lightFactor);
            const int bin = static_cast<int>(std::floor(h / (360.0 / kBinCount))) % kBinCount;
            const double rad = h * kDegToRad;

            binWeights[bin] += weight;
            binSin[bin] += std::sin(rad) * weight;
            binCos[bin] += std::cos(rad) * weight;
            binSat[bin] += s * weight;
        }
    }

    int bestBin = -1;
    double bestScore = 0.0;
    for (int b = 0; b < kBinCount; ++b) {
        const int prev = (b - 1 + kBinCount) % kBinCount;
        const int next = (b + 1) % kBinCount;
        const double score = binWeights[b] + 0.35 * (binWeights[prev] + binWeights[next]);
        if (score > bestScore) {
            bestScore = score;
            bestBin = b;
        }
    }

    if (bestBin == -1 || bestScore < 0.6) {
        return QColor(0xd4, 0xd4, 0xd8);
    }

    const int neighbors[3] = {
        (bestBin - 1 + kBinCount) % kBinCount,
        bestBin,
        (bestBin + 1) % kBinCount,
    };
    double totalWeight = 0.0;
    double sumSin = 0.0;
    double sumCos = 0.0;
    double sumSat = 0.0;
    for (int bin : neighbors) {
        totalWeight += binWeights[bin];
        sumSin += binSin[bin];
        sumCos += binCos[bin];
        sumSat += binSat[bin];
    }

    const double hueDeg = std::fmod(std::atan2(sumSin, sumCos) * kRadToDeg + 360.0, 360.0);
    const double avgSat = totalWeight > 0.0 ? sumSat / totalWeight : 0.45;
    const double sat = std::clamp(avgSat * 1.05, 0.50, 0.78);
    QColor out;
    out.setHslF(static_cast<float>(hueDeg / 360.0), static_cast<float>(sat), 0.66f);
    return out.toRgb();
}

void AppController::updateHeroBannerAccentUrl(const QString &url) {
    const QString trimmed = url.trimmed();
    activeHeroAccentUrl_ = trimmed;

    if (trimmed.isEmpty() || (config_ && !config_->dynamicBannerColors())) {
        if (hasHeroBannerAccent_) {
            hasHeroBannerAccent_ = false;
            emit heroBannerAccentChanged();
        }
        return;
    }

    if (heroAccentCache_.contains(trimmed)) {
        cacheAndApplyHeroAccent(trimmed, heroAccentCache_.value(trimmed), true);
        return;
    }

    requestHeroAccentExtraction(trimmed, true);
}

void AppController::preloadHeroBannerAccentUrl(const QString &url) {
    const QString trimmed = url.trimmed();
    if (trimmed.isEmpty() || (config_ && !config_->dynamicBannerColors())) return;
    if (heroAccentCache_.contains(trimmed)) return;
    requestHeroAccentExtraction(trimmed, false);
}

void AppController::requestHeroAccentExtraction(const QString &url, bool applyIfActive) {
    if (inFlightHeroExtractions_.contains(url)) return;

    const QUrl parsed(url);
    if (!parsed.isValid() || parsed.isEmpty()) return;

    if (parsed.isLocalFile()) {
        inFlightHeroExtractions_.insert(url);
        decodeHeroAccentFile(url, parsed.toLocalFile(), applyIfActive);
        return;
    }

    if (!thumbnailCache_) return;
    const QString cachedPath = thumbnailCache_->cachedFilePath(parsed);
    if (!cachedPath.isEmpty()) {
        inFlightHeroExtractions_.insert(url);
        decodeHeroAccentFile(url, cachedPath, applyIfActive);
        return;
    }

    if (parsed.scheme() == QLatin1String("http") || parsed.scheme() == QLatin1String("https")) {
        inFlightHeroExtractions_.insert(url);
        const quint64 reqId = thumbnailCache_->nextRequestId();
        pendingHeroThumbRequests_.insert(reqId, qMakePair(url, applyIfActive));
        thumbnailCache_->requestThumbnail(reqId, parsed);
    }
}

void AppController::decodeHeroAccentFile(const QString &url, const QString &localPath, bool applyIfActive) {
    auto state = heroExtractorState_;
    auto *task = QRunnable::create([state, url, localPath, applyIfActive]() {
        QImageReader reader(localPath);
        reader.setAutoTransform(true);
        const QSize orig = reader.size();
        if (orig.isValid() && (orig.width() > 300 || orig.height() > 300)) {
            reader.setScaledSize(orig.scaled(QSize(300, 300), Qt::KeepAspectRatio));
        }
        const QImage img = reader.read();
        const QColor accent = extractAccentFromImage(img);

        QMutexLocker locker(&state->mutex);
        if (!state->owner) return;
        AppController *owner = state->owner;
        QMetaObject::invokeMethod(
            owner,
            [state, url, accent, applyIfActive]() {
                QMutexLocker inner(&state->mutex);
                if (!state->owner) return;
                AppController *target = state->owner;
                inner.unlock();
                target->cacheAndApplyHeroAccent(url, accent, applyIfActive);
            },
            Qt::QueuedConnection);
    });
    QThreadPool::globalInstance()->start(task);
}

void AppController::cacheAndApplyHeroAccent(const QString &url, const QColor &color, bool applyIfActive) {
    inFlightHeroExtractions_.remove(url);
    if (!color.isValid()) return;

    if (!heroAccentCache_.contains(url)) {
        if (heroAccentCacheOrder_.size() >= 60) {
            const QString oldest = heroAccentCacheOrder_.takeFirst();
            heroAccentCache_.remove(oldest);
        }
        heroAccentCacheOrder_.append(url);
    }
    heroAccentCache_.insert(url, color);

    if ((!applyIfActive && activeHeroAccentUrl_ != url) ||
        activeHeroAccentUrl_ != url ||
        (config_ && !config_->dynamicBannerColors())) {
        return;
    }

    const bool changed = !hasHeroBannerAccent_ || heroBannerAccent_ != color;
    heroBannerAccent_ = color;
    hasHeroBannerAccent_ = true;
    if (changed) {
        emit heroBannerAccentChanged();
    }
}

}
