#pragma once

#include "core/AuthManager.h"
#include "core/Config.h"
#include "core/LibraryModels.h"
#include "core/PlaybackCoordinator.h"
#include "core/RelayClient.h"
#include "core/ThumbnailCache.h"

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

namespace relay::ui {

/// QML-facing application facade wiring RelayClient, LibraryModels, ThumbnailCache, AuthManager, and PlaybackCoordinator.
class AppController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(relay::core::ContinueWatchingModel *continueWatchingModel READ continueWatchingModel CONSTANT)
    Q_PROPERTY(relay::core::MovieListModel *moviesModel READ moviesModel CONSTANT)
    Q_PROPERTY(relay::core::TvShowListModel *tvShowsModel READ tvShowsModel CONSTANT)
    Q_PROPERTY(relay::core::TvEpisodeListModel *episodesModel READ episodesModel CONSTANT)

    Q_PROPERTY(QVariantList heroHome READ heroHome NOTIFY homeAndHeroChanged)
    Q_PROPERTY(QVariantList heroMovies READ heroMovies NOTIFY homeAndHeroChanged)
    Q_PROPERTY(QVariantList heroShows READ heroShows NOTIFY homeAndHeroChanged)
    Q_PROPERTY(QVariantList homeMovies READ homeMovies NOTIFY homeAndHeroChanged)
    Q_PROPERTY(QVariantList homeShows READ homeShows NOTIFY homeAndHeroChanged)

    Q_PROPERTY(bool loadingLibrary READ isLoadingLibrary NOTIFY loadingLibraryChanged)
    Q_PROPERTY(bool loadingShowDetails READ isLoadingShowDetails NOTIFY selectedShowChanged)

    Q_PROPERTY(QString selectedShowTitle READ selectedShowTitle NOTIFY selectedShowChanged)
    Q_PROPERTY(QString selectedShowPosterUrl READ selectedShowPosterUrl NOTIFY selectedShowChanged)
    Q_PROPERTY(QString selectedShowBackdropUrl READ selectedShowBackdropUrl NOTIFY selectedShowChanged)
    Q_PROPERTY(QString selectedShowOverview READ selectedShowOverview NOTIFY selectedShowChanged)
    Q_PROPERTY(QString selectedShowYear READ selectedShowYear NOTIFY selectedShowChanged)
    Q_PROPERTY(QVariantList selectedShowSeasons READ selectedShowSeasons NOTIFY selectedShowChanged)

    Q_PROPERTY(bool toastVisible READ isToastVisible NOTIFY toastChanged)
    Q_PROPERTY(QString toastMessage READ toastMessage NOTIFY toastChanged)
    Q_PROPERTY(QString toastLevel READ toastLevel NOTIFY toastChanged)

public:
    AppController(relay::core::Config *config,
                  relay::core::AuthManager *auth,
                  relay::core::RelayClient *client,
                  relay::core::PlaybackCoordinator *playback,
                  relay::core::ThumbnailCache *thumbnailCache = nullptr,
                  QObject *parent = nullptr);

    relay::core::ContinueWatchingModel *continueWatchingModel() { return &continueWatchingModel_; }
    relay::core::MovieListModel *moviesModel() { return &moviesModel_; }
    relay::core::TvShowListModel *tvShowsModel() { return &tvShowsModel_; }
    relay::core::TvEpisodeListModel *episodesModel() { return &episodesModel_; }
    relay::core::ThumbnailCache *thumbnailCache() const { return thumbnailCache_; }

    bool isLoadingLibrary() const { return pendingLibraryRequests_ > 0; }
    bool isLoadingShowDetails() const { return loadingShowDetails_; }

    QString selectedShowTitle() const { return selectedShowTitle_; }
    QString selectedShowPosterUrl() const { return selectedShowPosterUrl_; }
    QString selectedShowBackdropUrl() const { return selectedShowBackdropUrl_; }
    QString selectedShowOverview() const { return selectedShowOverview_; }
    QString selectedShowYear() const { return selectedShowYear_; }
    QVariantList selectedShowSeasons() const { return selectedShowSeasons_; }

    bool isToastVisible() const { return toastVisible_; }
    QString toastMessage() const { return toastMessage_; }
    QString toastLevel() const { return toastLevel_; }

    Q_INVOKABLE void refreshLibrary(bool manual = false);
    Q_INVOKABLE void reshuffleHome();
    Q_INVOKABLE void adjustUiScale(double delta);
    Q_INVOKABLE void resetUiScale();
    Q_INVOKABLE QString thumbnailSource(const QString &url,
                                        double cornerRadius = 0.0,
                                        int targetWidth = 0,
                                        int targetHeight = 0) const;
    Q_INVOKABLE void openShowDetails(const QString &showTitle, const QString &startYear = QString());

    Q_INVOKABLE QVariantMap movieByKey(const QString &groupKey) const;
    Q_INVOKABLE QVariantList movieVersionsForRow(int row) const;
    Q_INVOKABLE QVariantList movieVersionsForKey(const QString &groupKey) const;

    QVariantList heroHome() const { return heroHome_; }
    QVariantList heroMovies() const { return heroMovies_; }
    QVariantList heroShows() const { return heroShows_; }
    QVariantList homeMovies() const { return homeMovies_; }
    QVariantList homeShows() const { return homeShows_; }
    Q_INVOKABLE void playMovieVersion(int accountId,
                                        int torrentId,
                                        int fileId,
                                        const QString &title,
                                        const QString &year);
    Q_INVOKABLE void playEpisode(int accountId,
                                   int torrentId,
                                   int fileId,
                                   const QString &showTitle,
                                   int seasonNumber,
                                   int episodeNumber,
                                   const QString &episodeTitle);
    Q_INVOKABLE void playContinueWatching(int accountId,
                                            int torrentId,
                                            int fileId,
                                            const QString &mediaType,
                                            const QString &title,
                                            const QString &showTitle,
                                            int seasonNumber,
                                            int episodeNumber,
                                            const QString &episodeTitle);

    Q_INVOKABLE void copyCdnLink(int accountId, int torrentId, int fileId);
    Q_INVOKABLE void markCompleted(int accountId, int torrentId, int fileId);
    Q_INVOKABLE void showToast(const QString &message, const QString &level = QStringLiteral("info"));
    Q_INVOKABLE void dismissToast();
    Q_INVOKABLE static QString formatDuration(double seconds);

signals:
    void loadingLibraryChanged();
    void homeAndHeroChanged();
    void selectedShowChanged();
    void toastChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct CopyTarget {
        int accountId = 0;
        int torrentId = 0;
        int fileId = 0;
    };

    void decrementLibraryPending();
    void clearLibraryState();
    void rebuildRandomCatalog();

    relay::core::Config *config_ = nullptr;
    relay::core::AuthManager *auth_ = nullptr;
    relay::core::RelayClient *client_ = nullptr;
    relay::core::PlaybackCoordinator *playback_ = nullptr;
    relay::core::ThumbnailCache *thumbnailCache_ = nullptr;

    relay::core::ContinueWatchingModel continueWatchingModel_;
    relay::core::MovieListModel moviesModel_;
    relay::core::TvShowListModel tvShowsModel_;
    relay::core::TvEpisodeListModel episodesModel_;

    int pendingLibraryRequests_ = 0;
    bool loadingShowDetails_ = false;
    bool manualRefreshInFlight_ = false;
    bool anyLibraryDiff_ = false;
    bool moviesLoaded_ = false;
    bool tvShowsLoaded_ = false;

    QString selectedShowTitle_;
    QString selectedShowPosterUrl_;
    QString selectedShowBackdropUrl_;
    QString selectedShowOverview_;
    QString selectedShowYear_;
    QVariantList selectedShowSeasons_;

    std::optional<CopyTarget> pendingCopyTarget_;

    bool toastVisible_ = false;
    QString toastMessage_;
    QString toastLevel_ = QStringLiteral("info");
    QTimer toastTimer_;

    QVariantList heroHome_;
    QVariantList heroMovies_;
    QVariantList heroShows_;
    QVariantList homeMovies_;
    QVariantList homeShows_;
    double wheelDeltaAccumulator_ = 0.0;
};

} // namespace relay::ui
