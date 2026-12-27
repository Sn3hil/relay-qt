#pragma once

#include "core/AuthManager.h"
#include "core/Config.h"
#include "core/LibraryModels.h"
#include "core/PlaybackCoordinator.h"
#include "core/RelayClient.h"
#include "core/ThumbnailCache.h"

#include <QColor>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include <memory>

namespace relay::player {
class MpvController;
}

namespace relay::ui {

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

    Q_PROPERTY(QString selectedShowTitle READ selectedShowTitle NOTIFY selectedShowChanged)
    Q_PROPERTY(QString selectedShowPosterUrl READ selectedShowPosterUrl NOTIFY selectedShowChanged)
    Q_PROPERTY(QString selectedShowBackdropUrl READ selectedShowBackdropUrl NOTIFY selectedShowChanged)
    Q_PROPERTY(QString selectedShowOverview READ selectedShowOverview NOTIFY selectedShowChanged)
    Q_PROPERTY(QString selectedShowYear READ selectedShowYear NOTIFY selectedShowChanged)
    Q_PROPERTY(QVariantList selectedShowSeasons READ selectedShowSeasons NOTIFY selectedShowChanged)

    Q_PROPERTY(bool toastVisible READ isToastVisible NOTIFY toastChanged)
    Q_PROPERTY(QString toastMessage READ toastMessage NOTIFY toastChanged)
    Q_PROPERTY(QString toastLevel READ toastLevel NOTIFY toastChanged)
    Q_PROPERTY(QColor heroBannerAccent READ heroBannerAccent NOTIFY heroBannerAccentChanged)
    Q_PROPERTY(bool hasHeroBannerAccent READ hasHeroBannerAccent NOTIFY heroBannerAccentChanged)

public:
    AppController(relay::core::Config *config,
                  relay::core::AuthManager *auth,
                  relay::core::RelayClient *client,
                  relay::core::PlaybackCoordinator *playback,
                  relay::core::ThumbnailCache *thumbnailCache = nullptr,
                  QObject *parent = nullptr);
    ~AppController() override;

    relay::core::ContinueWatchingModel *continueWatchingModel() { return &continueWatchingModel_; }
    relay::core::MovieListModel *moviesModel() { return &moviesModel_; }
    relay::core::TvShowListModel *tvShowsModel() { return &tvShowsModel_; }
    relay::core::TvEpisodeListModel *episodesModel() { return &episodesModel_; }
    relay::core::ThumbnailCache *thumbnailCache() const { return thumbnailCache_; }

    bool isLoadingLibrary() const { return !pendingLibraryOps_.isEmpty(); }

    QString selectedShowTitle() const { return selectedShowTitle_; }
    QString selectedShowPosterUrl() const { return selectedShowPosterUrl_; }
    QString selectedShowBackdropUrl() const { return selectedShowBackdropUrl_; }
    QString selectedShowOverview() const { return selectedShowOverview_; }
    QString selectedShowYear() const { return selectedShowYear_; }
    QVariantList selectedShowSeasons() const { return selectedShowSeasons_; }

    bool isToastVisible() const { return toastVisible_; }
    QString toastMessage() const { return toastMessage_; }
    QString toastLevel() const { return toastLevel_; }

    QColor heroBannerAccent() const { return heroBannerAccent_; }
    bool hasHeroBannerAccent() const { return hasHeroBannerAccent_; }
    Q_INVOKABLE void updateHeroBannerAccentUrl(const QString &url);
    Q_INVOKABLE void preloadHeroBannerAccentUrl(const QString &url);
    static QColor extractAccentFromImage(const QImage &image);

    Q_INVOKABLE void refreshLibrary(bool manual = false);
    void setMpvController(relay::player::MpvController *mpv);
    Q_INVOKABLE void adjustUiScale(double delta);
    Q_INVOKABLE void resetUiScale();
    Q_INVOKABLE QString thumbnailSource(const QString &url,
                                        double cornerRadius = 0.0,
                                        int targetWidth = 0,
                                        int targetHeight = 0) const;
    Q_INVOKABLE void openShowDetails(const QString &showTitle, const QString &startYear = QString());

    Q_INVOKABLE QVariantMap movieByKey(const QString &groupKey) const;
    Q_INVOKABLE QVariantList movieVersionsForKey(const QString &groupKey) const;
    Q_INVOKABLE QVariantList episodeVersionsForRow(int row) const;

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

    Q_INVOKABLE void showToast(const QString &message, const QString &level = QStringLiteral("info"));
    Q_INVOKABLE void dismissToast();
    Q_INVOKABLE static QString formatDuration(double seconds);
    Q_INVOKABLE static QString localPathFromUrl(const QUrl &url);

signals:
    void loadingLibraryChanged();
    void homeAndHeroChanged();
    void selectedShowChanged();
    void toastChanged();
    void heroBannerAccentChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void completeLibraryOp(const QString &op);
    void clearSelectedShow();
    void clearLibraryState();
    void rebuildRandomCatalog();
    void requestHeroAccentExtraction(const QString &url, bool applyIfActive);
    void decodeHeroAccentFile(const QString &url, const QString &localPath, bool applyIfActive);
    void cacheAndApplyHeroAccent(const QString &url, const QColor &color, bool applyIfActive);

    struct HeroExtractorState;
    std::shared_ptr<HeroExtractorState> heroExtractorState_;
    QString activeHeroAccentUrl_;
    QColor heroBannerAccent_;
    bool hasHeroBannerAccent_ = false;
    QHash<QString, QColor> heroAccentCache_;
    QStringList heroAccentCacheOrder_;
    QHash<quint64, QPair<QString, bool>> pendingHeroThumbRequests_;
    QSet<QString> inFlightHeroExtractions_;

    relay::core::Config *config_ = nullptr;
    relay::core::AuthManager *auth_ = nullptr;
    relay::core::RelayClient *client_ = nullptr;
    relay::core::PlaybackCoordinator *playback_ = nullptr;
    relay::core::ThumbnailCache *thumbnailCache_ = nullptr;
    QPointer<relay::player::MpvController> mpvController_;

    relay::core::ContinueWatchingModel continueWatchingModel_;
    relay::core::MovieListModel moviesModel_;
    relay::core::TvShowListModel tvShowsModel_;
    relay::core::TvEpisodeListModel episodesModel_;

    QSet<QString> pendingLibraryOps_;
    bool emittingSnapshots_ = false;
    bool wasPlaybackActive_ = false;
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

}
