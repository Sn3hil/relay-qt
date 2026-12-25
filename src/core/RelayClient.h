#pragma once

#include "core/AuthManager.h"
#include "core/Config.h"
#include "core/RelayTypes.h"

#include <QHash>
#include <QList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <functional>
#include <optional>

namespace relay::core {

class RelayClient final : public QObject {
    Q_OBJECT

public:
    RelayClient(Config *config,
                AuthManager *auth,
                QNetworkAccessManager *nam = nullptr,
                QObject *parent = nullptr);
    ~RelayClient() override;

    void clearEtagCache();
    void setCacheDirectory(const QString &dirPath);
    void emitCachedLibrarySnapshots();
    void setConflictRetryDelayMs(int ms) { conflictRetryDelayMs_ = ms; }

    void fetchMovies(std::optional<int> accountId = std::nullopt);
    void fetchTvShows(std::optional<int> accountId = std::nullopt);
    void fetchTvShowDetails(const QString &showTitle);
    void fetchContinueWatching();

    void requestCdnLink(int accountId, int torrentId, int fileId);
    void fetchProgress(int accountId, int torrentId, int fileId);
    void reportProgress(int accountId,
                        int torrentId,
                        int fileId,
                        double position,
                        std::optional<double> duration,
                        bool completed);
    void fetchNextEpisode(int accountId, int torrentId, int fileId);

signals:
    void moviesFetched(const QList<MovieItem> &movies, bool fromCache);
    void tvShowsFetched(const QList<TvShowSummary> &shows, bool fromCache);
    void tvShowDetailsFetched(const TvShowDetails &details, bool fromCache);
    void continueWatchingFetched(const QList<ContinueWatchingItem> &items, bool fromCache);

    void cdnLinkReady(int accountId, int torrentId, int fileId, const QString &url);
    void progressFetched(int accountId, int torrentId, int fileId, const PlaybackProgress &progress);
    void nextEpisodeFetched(int accountId, int torrentId, int fileId, const NextEpisodeInfo &next);

    void requestFailed(const QString &operation, int httpStatus, const QString &message);
    void playbackRequestFailed(const QString &operation,
                               int accountId,
                               int torrentId,
                               int fileId,
                               int httpStatus,
                               const QString &message);

private:
    struct CachedEntry {
        QString etag;
        QByteArray payload;
    };

    struct ItemKey {
        int accountId = 0;
        int torrentId = 0;
        int fileId = 0;
        bool valid = false;
    };

    void abortInFlightRequests();
    QNetworkRequest makeAuthorizedRequest(const QString &pathAndQuery, const QString &ifNoneMatch = {}) const;
    CachedEntry lookupCacheEntry(const QString &pathAndQuery) const;
    void saveCacheEntry(const QString &pathAndQuery, const QString &etag, const QByteArray &payload);
    QString diskCacheFilePath(const QString &pathAndQuery) const;
    void getWithEtag(const QString &operation,
                     const QString &pathAndQuery,
                     const std::function<void(const QJsonObject &obj, bool fromCache)> &onSuccess,
                     QPointer<QNetworkReply> *trackReply = nullptr);
    void postJsonWithRetry(const QString &operation,
                           const QString &path,
                           const QJsonObject &body,
                           bool retryOn409,
                           int attempt,
                           quint64 epoch,
                           ItemKey itemKey,
                           const std::function<void(const QJsonObject &obj)> &onSuccess);
    void emitFailure(const QString &operation,
                     int status,
                     const QByteArray &body,
                     const QString &fallback,
                     ItemKey itemKey = ItemKey{0, 0, 0, false});

    Config *config_ = nullptr;
    AuthManager *auth_ = nullptr;
    QNetworkAccessManager *nam_ = nullptr;
    int conflictRetryDelayMs_ = 1500;
    quint64 requestEpoch_ = 0;
    QString lastBearerToken_;
    QString cacheDir_;
    QHash<QString, CachedEntry> etagCache_;
    QList<QPointer<QNetworkReply>> activeReplies_;
    QPointer<QNetworkReply> activeShowDetailsReply_;
    QList<QPointer<QTimer>> pendingRetryTimers_;
};

}
