#pragma once

#include "core/AuthManager.h"
#include "core/Config.h"
#include "core/RelayTypes.h"

#include <QHash>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>

#include <functional>
#include <optional>

namespace relay::core {

/// HTTP client for all Bearer-compatible Relay endpoints.
class RelayClient final : public QObject {
    Q_OBJECT

public:
    RelayClient(Config *config,
                AuthManager *auth,
                QNetworkAccessManager *nam = nullptr,
                QObject *parent = nullptr);

    void clearEtagCache();
    void setCacheDirectory(const QString &dirPath);
    void emitCachedLibrarySnapshots();
    void setConflictRetryDelayMs(int ms) { conflictRetryDelayMs_ = ms; }

    void fetchAccounts();
    void syncAccount(int accountId, bool forceFullSync = false);

    void fetchMovies(std::optional<int> accountId = std::nullopt);
    void fetchTvShows(std::optional<int> accountId = std::nullopt);
    void fetchTvShowDetails(const QString &showTitle);
    void fetchContinueWatching();

    void markContinueWatchingComplete(int accountId, int torrentId, int fileId);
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
    void accountsFetched(const QList<TorBoxAccount> &accounts);
    void syncCompleted(int accountId, const SyncResult &result);
    void moviesFetched(const QList<MovieItem> &movies, bool fromCache);
    void tvShowsFetched(const QList<TvShowSummary> &shows, bool fromCache);
    void tvShowDetailsFetched(const TvShowDetails &details, bool fromCache);
    void continueWatchingFetched(const QList<ContinueWatchingItem> &items, bool fromCache);
    void continueWatchingCompleted(int accountId, int torrentId, int fileId);

    void cdnLinkReady(int accountId, int torrentId, int fileId, const QString &url);
    void progressFetched(int accountId, int torrentId, int fileId, const PlaybackProgress &progress);
    void progressReported(int accountId, int torrentId, int fileId);
    void nextEpisodeFetched(int accountId, int torrentId, int fileId, const NextEpisodeInfo &next);

    void requestFailed(const QString &operation, int httpStatus, const QString &message);

private:
    struct CachedEntry {
        QString etag;
        QByteArray payload;
    };

    QNetworkRequest makeAuthorizedRequest(const QString &pathAndQuery, const QString &ifNoneMatch = {}) const;
    CachedEntry lookupCacheEntry(const QString &pathAndQuery) const;
    void saveCacheEntry(const QString &pathAndQuery, const QString &etag, const QByteArray &payload);
    QString diskCacheFilePath(const QString &pathAndQuery) const;
    void getWithEtag(const QString &operation,
                     const QString &pathAndQuery,
                     const std::function<void(const QJsonObject &obj, bool fromCache)> &onSuccess);
    void postJsonWithRetry(const QString &operation,
                           const QString &path,
                           const QJsonObject &body,
                           bool retryOn409,
                           int attempt,
                           const std::function<void(const QJsonObject &obj)> &onSuccess);
    void emitFailure(const QString &operation, int status, const QByteArray &body, const QString &fallback);

    Config *config_ = nullptr;
    AuthManager *auth_ = nullptr;
    QNetworkAccessManager *nam_ = nullptr;
    bool ownsNam_ = false;
    int conflictRetryDelayMs_ = 1500;
    QString cacheDir_;
    QHash<QString, CachedEntry> etagCache_;
};

} // namespace relay::core
