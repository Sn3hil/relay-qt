#include "core/RelayClient.h"
#include "core/Log.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QPointer>
#include <QSaveFile>
#include <QTimer>
#include <QUrl>

namespace relay::core {

QString extractApiErrorMessage(const QByteArray &body, const QString &fallback);

namespace {

constexpr int kApiRequestTimeoutMs = 15000;

QString withOptionalAccountId(const QString &path, std::optional<int> accountId) {
    if (!accountId.has_value()) return path;
    return QStringLiteral("%1?account_id=%2").arg(path).arg(*accountId);
}

QString encodePathSegment(const QString &segment) {
    QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(segment));
    encoded.replace(QLatin1Char('.'), QStringLiteral("%2E"));
    return encoded;
}

}

RelayClient::RelayClient(Config *config,
                         AuthManager *auth,
                         QNetworkAccessManager *nam,
                         QObject *parent)
    : QObject(parent)
    , config_(config)
    , auth_(auth)
    , nam_(nam) {
    if (!nam_) {
        nam_ = new QNetworkAccessManager(this);
    }
    if (auth_) {
        lastBearerToken_ = auth_->bearerToken();
    }
    connect(config_, &Config::serverUrlChanged, this, &RelayClient::clearEtagCache);
    connect(auth_, &AuthManager::authStateChanged, this, [this]() {
        const QString currentToken = auth_->bearerToken();
        if (currentToken.isEmpty() || (!lastBearerToken_.isEmpty() && currentToken != lastBearerToken_)) {
            clearEtagCache();
        }
        lastBearerToken_ = currentToken;
    });
}

RelayClient::~RelayClient() {
    abortInFlightRequests();
}

void RelayClient::abortInFlightRequests() {
    ++requestEpoch_;
    const auto timers = std::move(pendingRetryTimers_);
    for (const auto &t : timers) {
        if (t) {
            t->stop();
            t->deleteLater();
        }
    }
    const auto replies = std::move(activeReplies_);
    for (const auto &r : replies) {
        if (r) {
            r->disconnect(this);
            r->abort();
            r->deleteLater();
        }
    }
}

void RelayClient::clearEtagCache() {
    abortInFlightRequests();
    etagCache_.clear();
    if (!cacheDir_.isEmpty()) {
        const QDir dir(cacheDir_);
        if (dir.exists()) {
            const QStringList files = dir.entryList({QStringLiteral("*.json")}, QDir::Files);
            for (const QString &f : files) {
                QFile::remove(dir.filePath(f));
            }
        }
    }
}

void RelayClient::setCacheDirectory(const QString &dirPath) {
    cacheDir_ = dirPath;
    if (!cacheDir_.isEmpty()) {
        QDir().mkpath(cacheDir_);
    }
}

QString RelayClient::diskCacheFilePath(const QString &pathAndQuery) const {
    if (cacheDir_.isEmpty()) return {};
    const QByteArray key = (config_->serverUrl() + QLatin1Char('|') + pathAndQuery).toUtf8();
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex().left(24));
    return QDir(cacheDir_).filePath(hash + QStringLiteral(".json"));
}

RelayClient::CachedEntry RelayClient::lookupCacheEntry(const QString &pathAndQuery) const {
    const auto it = etagCache_.constFind(pathAndQuery);
    if (it != etagCache_.constEnd()) return it.value();

    const QString path = diskCacheFilePath(pathAndQuery);
    if (path.isEmpty()) return {};
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};

    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return {};
    const QJsonObject obj = doc.object();
    CachedEntry entry;
    entry.etag = obj.value(QStringLiteral("etag")).toString();
    entry.payload = QJsonDocument(obj.value(QStringLiteral("data")).toObject()).toJson(QJsonDocument::Compact);
    return entry;
}

void RelayClient::saveCacheEntry(const QString &pathAndQuery, const QString &etag, const QByteArray &payload) {
    etagCache_.insert(pathAndQuery, CachedEntry{etag, payload});
    const QString path = diskCacheFilePath(pathAndQuery);
    if (path.isEmpty()) return;

    const QJsonDocument parsed = QJsonDocument::fromJson(payload);
    if (!parsed.isObject()) return;

    QJsonObject wrapper;
    wrapper.insert(QStringLiteral("etag"), etag);
    wrapper.insert(QStringLiteral("data"), parsed.object());
    QSaveFile out(path);
    if (out.open(QIODevice::WriteOnly)) {
        const QByteArray bytes = QJsonDocument(wrapper).toJson(QJsonDocument::Compact);
        if (out.write(bytes) == bytes.size()) {
            out.commit();
        }
    }
}

void RelayClient::emitCachedLibrarySnapshots() {
    auto loadObj = [this](const QString &path) -> std::optional<QJsonObject> {
        const CachedEntry entry = lookupCacheEntry(path);
        if (entry.payload.isEmpty()) return std::nullopt;
        const QJsonDocument doc = QJsonDocument::fromJson(entry.payload);
        if (!doc.isObject()) return std::nullopt;
        return doc.object();
    };

    if (const auto obj = loadObj(QStringLiteral("/api/library/movies"))) {
        QList<MovieItem> items;
        for (const QJsonValue &v : obj->value(QStringLiteral("items")).toArray()) {
            if (v.isObject()) items.append(MovieItem::fromJson(v.toObject()));
        }
        emit moviesFetched(items, true);
    }
    if (const auto obj = loadObj(QStringLiteral("/api/library/tv"))) {
        QList<TvShowSummary> shows;
        for (const QJsonValue &v : obj->value(QStringLiteral("shows")).toArray()) {
            if (v.isObject()) shows.append(TvShowSummary::fromJson(v.toObject()));
        }
        emit tvShowsFetched(shows, true);
    }
    if (const auto obj = loadObj(QStringLiteral("/api/library/continue-watching"))) {
        QList<ContinueWatchingItem> items;
        for (const QJsonValue &v : obj->value(QStringLiteral("items")).toArray()) {
            if (v.isObject()) items.append(ContinueWatchingItem::fromJson(v.toObject()));
        }
        emit continueWatchingFetched(items, true);
    }
}

QNetworkRequest RelayClient::makeAuthorizedRequest(const QString &pathAndQuery,
                                                   const QString &ifNoneMatch) const {
    const QUrl url(config_->serverUrl() + pathAndQuery);
    QNetworkRequest req(url);
    req.setTransferTimeout(kApiRequestTimeoutMs);
    if (!auth_->bearerToken().isEmpty()) {
        req.setRawHeader("Authorization", QByteArray("Bearer ") + auth_->bearerToken().toUtf8());
    }
    if (!ifNoneMatch.isEmpty()) {
        req.setRawHeader("If-None-Match", ifNoneMatch.toUtf8());
    }
    return req;
}

void RelayClient::emitFailure(const QString &operation,
                              int status,
                              const QByteArray &body,
                              const QString &fallback,
                              ItemKey itemKey) {
    const QString msg = extractApiErrorMessage(
        body, fallback.isEmpty() ? QStringLiteral("HTTP %1").arg(status) : fallback);
    qCWarning(relayApi) << operation << "failed (" << status << "):" << msg;
    emit requestFailed(operation, status, msg);
    if (itemKey.valid) {
        emit playbackRequestFailed(operation, itemKey.accountId, itemKey.torrentId, itemKey.fileId, status, msg);
    }
}

void RelayClient::getWithEtag(
    const QString &operation,
    const QString &pathAndQuery,
    const std::function<void(const QJsonObject &obj, bool fromCache)> &onSuccess,
    QPointer<QNetworkReply> *trackReply) {
    const quint64 epoch = requestEpoch_;
    const CachedEntry cached = lookupCacheEntry(pathAndQuery);
    QNetworkRequest req = makeAuthorizedRequest(pathAndQuery, cached.etag);

    QNetworkReply *reply = nam_->get(req);
    activeReplies_.append(reply);
    if (trackReply) {
        *trackReply = reply;
    }
    connect(reply, &QNetworkReply::finished, this, [this, reply, epoch, operation, pathAndQuery, onSuccess, trackReply]() {
        activeReplies_.removeOne(reply);
        if (trackReply && *trackReply == reply) {
            trackReply->clear();
        }
        reply->deleteLater();
        if (epoch != requestEpoch_) return;

        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();

        if (status == 304) {
            const CachedEntry entry = lookupCacheEntry(pathAndQuery);
            if (!entry.payload.isEmpty()) {
                etagCache_.insert(pathAndQuery, entry);
                const QJsonDocument doc = QJsonDocument::fromJson(entry.payload);
                if (doc.isObject()) {
                    onSuccess(doc.object(), true);
                    return;
                }
            }
            emitFailure(operation, 304, body, QStringLiteral("Received 304 without cached body"));
            return;
        }

        if (reply->error() != QNetworkReply::NoError || status < 200 || status >= 300) {
            emitFailure(operation, status, body, reply->errorString());
            return;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(body);
        if (!doc.isObject()) {
            emitFailure(operation, status, body, QStringLiteral("Invalid JSON response"));
            return;
        }

        const QByteArray compactPayload = QJsonDocument(doc.object()).toJson(QJsonDocument::Compact);
        const CachedEntry prevEntry = lookupCacheEntry(pathAndQuery);
        const bool payloadUnchanged = !prevEntry.payload.isEmpty() && prevEntry.payload == compactPayload;

        const QByteArray etagHeader = reply->rawHeader("ETag");
        if (!etagHeader.isEmpty() || pathAndQuery.startsWith(QLatin1String("/api/library/"))) {
            saveCacheEntry(pathAndQuery, QString::fromUtf8(etagHeader), compactPayload);
        }
        onSuccess(doc.object(), payloadUnchanged);
    });
}

void RelayClient::postJsonWithRetry(const QString &operation,
                                    const QString &path,
                                    const QJsonObject &body,
                                    bool retryOn409,
                                    int attempt,
                                    quint64 epoch,
                                    ItemKey itemKey,
                                    const std::function<void(const QJsonObject &obj)> &onSuccess) {
    if (epoch != requestEpoch_) return;

    QNetworkRequest req = makeAuthorizedRequest(path);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    const QByteArray rawBody = QJsonDocument(body).toJson(QJsonDocument::Compact);

    QNetworkReply *reply = nam_->post(req, rawBody);
    activeReplies_.append(reply);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, epoch, itemKey, operation, path, body, retryOn409, attempt, onSuccess]() {
                activeReplies_.removeOne(reply);
                reply->deleteLater();
                if (epoch != requestEpoch_) return;

                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const QByteArray respBody = reply->readAll();

                if (status == 409 && retryOn409 && attempt == 0) {
                    qCDebug(relayApi) << operation << "hit 409 lock; retrying in" << conflictRetryDelayMs_ << "ms";
                    auto *timer = new QTimer(this);
                    timer->setSingleShot(true);
                    pendingRetryTimers_.append(timer);
                    connect(timer, &QTimer::timeout, this,
                            [this, timer, epoch, itemKey, operation, path, body, onSuccess]() {
                                pendingRetryTimers_.removeOne(timer);
                                timer->deleteLater();
                                if (epoch != requestEpoch_) return;
                                postJsonWithRetry(operation, path, body, false, 1, epoch, itemKey, onSuccess);
                            });
                    timer->start(conflictRetryDelayMs_);
                    return;
                }

                if (reply->error() != QNetworkReply::NoError || status < 200 || status >= 300) {
                    emitFailure(operation, status, respBody, reply->errorString(), itemKey);
                    return;
                }

                const QJsonDocument doc = QJsonDocument::fromJson(respBody);
                if (!doc.isObject()) {
                    emitFailure(operation, status, respBody, QStringLiteral("Invalid JSON response"), itemKey);
                    return;
                }
                onSuccess(doc.object());
            });
}

void RelayClient::fetchMovies(std::optional<int> accountId) {
    const QString path = withOptionalAccountId(QStringLiteral("/api/library/movies"), accountId);
    getWithEtag(QStringLiteral("fetchMovies"), path, [this](const QJsonObject &obj, bool fromCache) {
        QList<MovieItem> items;
        const QJsonArray arr = obj.value(QStringLiteral("items")).toArray();
        items.reserve(arr.size());
        for (const QJsonValue &v : arr) {
            if (v.isObject()) items.append(MovieItem::fromJson(v.toObject()));
        }
        emit moviesFetched(items, fromCache);
    });
}

void RelayClient::fetchTvShows(std::optional<int> accountId) {
    const QString path = withOptionalAccountId(QStringLiteral("/api/library/tv"), accountId);
    getWithEtag(QStringLiteral("fetchTvShows"), path, [this](const QJsonObject &obj, bool fromCache) {
        QList<TvShowSummary> shows;
        const QJsonArray arr = obj.value(QStringLiteral("shows")).toArray();
        shows.reserve(arr.size());
        for (const QJsonValue &v : arr) {
            if (v.isObject()) shows.append(TvShowSummary::fromJson(v.toObject()));
        }
        emit tvShowsFetched(shows, fromCache);
    });
}

void RelayClient::fetchTvShowDetails(const QString &showTitle) {
    if (activeShowDetailsReply_) {
        QNetworkReply *prev = activeShowDetailsReply_;
        activeShowDetailsReply_.clear();
        activeReplies_.removeOne(prev);
        prev->disconnect(this);
        prev->abort();
        prev->deleteLater();
    }
    const QString path = QStringLiteral("/api/library/tv/") + encodePathSegment(showTitle);
    getWithEtag(QStringLiteral("fetchTvShowDetails"), path, [this](const QJsonObject &obj, bool fromCache) {
        TvShowDetails details;
        const QJsonObject showObj = obj.value(QStringLiteral("show")).toObject();
        details.showTitle = showObj.value(QStringLiteral("showTitle")).toString();
        details.posterUrl = showObj.value(QStringLiteral("posterUrl")).toString();
        details.backdropUrl = showObj.value(QStringLiteral("backdropUrl")).toString();
        details.overview = showObj.value(QStringLiteral("overview")).toString();
        details.tmdbId = showObj.value(QStringLiteral("tmdbId")).toInt();

        const QJsonArray seasonsArr = obj.value(QStringLiteral("seasons")).toArray();
        details.seasons.reserve(seasonsArr.size());
        for (const QJsonValue &sv : seasonsArr) {
            if (!sv.isObject()) continue;
            const QJsonObject so = sv.toObject();
            TvSeasonGroup group;
            group.seasonNumber = so.value(QStringLiteral("seasonNumber")).toInt();
            const QJsonArray epsArr = so.value(QStringLiteral("episodes")).toArray();
            group.episodes.reserve(epsArr.size());
            for (const QJsonValue &ev : epsArr) {
                if (ev.isObject()) group.episodes.append(TvEpisodeItem::fromJson(ev.toObject()));
            }
            details.seasons.append(group);
        }
        emit tvShowDetailsFetched(details, fromCache);
    }, &activeShowDetailsReply_);
}

void RelayClient::fetchContinueWatching() {
    getWithEtag(QStringLiteral("fetchContinueWatching"), QStringLiteral("/api/library/continue-watching"),
                [this](const QJsonObject &obj, bool fromCache) {
                    QList<ContinueWatchingItem> items;
                    const QJsonArray arr = obj.value(QStringLiteral("items")).toArray();
                    items.reserve(arr.size());
                    for (const QJsonValue &v : arr) {
                        if (v.isObject()) items.append(ContinueWatchingItem::fromJson(v.toObject()));
                    }
                    emit continueWatchingFetched(items, fromCache);
                });
}

void RelayClient::requestCdnLink(int accountId, int torrentId, int fileId) {
    QJsonObject payload;
    payload.insert(QStringLiteral("account_id"), accountId);
    payload.insert(QStringLiteral("torrent_id"), torrentId);
    payload.insert(QStringLiteral("file_id"), fileId);

    const ItemKey key{accountId, torrentId, fileId, true};
    postJsonWithRetry(QStringLiteral("requestCdnLink"), QStringLiteral("/api/cdn-link"), payload, true, 0,
                      requestEpoch_, key, [this, key](const QJsonObject &obj) {
                          const QString url = obj.value(QStringLiteral("url")).toString();
                          if (url.isEmpty()) {
                              emitFailure(QStringLiteral("requestCdnLink"), 200, {},
                                          QStringLiteral("Missing stream URL in /api/cdn-link response"), key);
                              return;
                          }
                          emit cdnLinkReady(key.accountId, key.torrentId, key.fileId, url);
                      });
}

void RelayClient::fetchProgress(int accountId, int torrentId, int fileId) {
    const quint64 epoch = requestEpoch_;
    const ItemKey key{accountId, torrentId, fileId, true};
    const QString path = QStringLiteral("/api/progress?account_id=%1&torrent_id=%2&file_id=%3")
                             .arg(accountId)
                             .arg(torrentId)
                             .arg(fileId);
    QNetworkRequest req = makeAuthorizedRequest(path);
    QNetworkReply *reply = nam_->get(req);
    activeReplies_.append(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, epoch, key]() {
        activeReplies_.removeOne(reply);
        reply->deleteLater();
        if (epoch != requestEpoch_) return;

        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        if (reply->error() != QNetworkReply::NoError || status < 200 || status >= 300) {
            emitFailure(QStringLiteral("fetchProgress"), status, body, reply->errorString(), key);
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(body);
        if (!doc.isObject()) {
            emitFailure(QStringLiteral("fetchProgress"), status, body, QStringLiteral("Invalid JSON response"), key);
            return;
        }
        emit progressFetched(key.accountId, key.torrentId, key.fileId, PlaybackProgress::fromJson(doc.object()));
    });
}

void RelayClient::reportProgress(int accountId,
                                 int torrentId,
                                 int fileId,
                                 double position,
                                 std::optional<double> duration,
                                 bool completed) {
    QJsonObject payload;
    payload.insert(QStringLiteral("account_id"), accountId);
    payload.insert(QStringLiteral("torrent_id"), torrentId);
    payload.insert(QStringLiteral("file_id"), fileId);
    payload.insert(QStringLiteral("position"), position);
    if (duration.has_value()) {
        payload.insert(QStringLiteral("duration"), *duration);
    } else {
        payload.insert(QStringLiteral("duration"), QJsonValue::Null);
    }
    payload.insert(QStringLiteral("completed"), completed);

    const ItemKey key{accountId, torrentId, fileId, false};
    postJsonWithRetry(QStringLiteral("reportProgress"), QStringLiteral("/api/progress"), payload, false, 0,
                      requestEpoch_, key, [](const QJsonObject &) {});
}

void RelayClient::fetchNextEpisode(int accountId, int torrentId, int fileId) {
    QJsonObject payload;
    payload.insert(QStringLiteral("account_id"), accountId);
    payload.insert(QStringLiteral("torrent_id"), torrentId);
    payload.insert(QStringLiteral("file_id"), fileId);

    const ItemKey key{accountId, torrentId, fileId, true};
    postJsonWithRetry(QStringLiteral("fetchNextEpisode"), QStringLiteral("/api/next-episode"), payload, true, 0,
                      requestEpoch_, key, [this, key](const QJsonObject &obj) {
                          emit nextEpisodeFetched(key.accountId, key.torrentId, key.fileId, NextEpisodeInfo::fromJson(obj));
                      });
}

}
