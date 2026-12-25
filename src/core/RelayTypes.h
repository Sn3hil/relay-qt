#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

namespace relay::core {

struct MovieItem {
    int id = 0;
    int accountId = 0;
    int torrentId = 0;
    int fileId = 0;
    QString filename;
    QString shortName;
    qint64 size = 0;
    QString sizeFormatted;
    int tmdbId = 0;
    QString title;
    QString year;
    QString posterUrl;
    QString backdropUrl;
    QString overview;
    int percent = 0;
    bool completed = false;

    static MovieItem fromJson(const QJsonObject &obj) {
        MovieItem m;
        m.id = obj.value(QStringLiteral("id")).toInt();
        m.accountId = obj.value(QStringLiteral("account_id")).toInt();
        m.torrentId = obj.value(QStringLiteral("torrent_id")).toInt();
        m.fileId = obj.value(QStringLiteral("file_id")).toInt();
        m.filename = obj.value(QStringLiteral("filename")).toString();
        m.shortName = obj.value(QStringLiteral("short_name")).toString();
        m.size = obj.value(QStringLiteral("size")).toInteger(0);
        m.sizeFormatted = obj.value(QStringLiteral("sizeFormatted")).toString();
        m.tmdbId = obj.value(QStringLiteral("tmdb_id")).toInt();
        m.title = obj.value(QStringLiteral("title")).toString();
        if (m.title.isEmpty()) m.title = m.shortName.isEmpty() ? m.filename : m.shortName;
        m.year = obj.value(QStringLiteral("year")).toString();
        m.posterUrl = obj.value(QStringLiteral("poster_url")).toString();
        m.backdropUrl = obj.value(QStringLiteral("backdrop_url")).toString();
        m.overview = obj.value(QStringLiteral("overview")).toString();
        m.percent = obj.value(QStringLiteral("percent")).toInt();
        m.completed = obj.value(QStringLiteral("completed")).toBool();
        return m;
    }
};

struct TvShowSummary {
    QString showTitle;
    int tmdbId = 0;
    QString posterUrl;
    QString backdropUrl;
    QString overview;
    int seasonCount = 0;
    int episodeCount = 0;
    QString startYear;

    static TvShowSummary fromJson(const QJsonObject &obj) {
        TvShowSummary s;
        s.showTitle = obj.value(QStringLiteral("show_title")).toString();
        s.tmdbId = obj.value(QStringLiteral("tmdb_id")).toInt();
        s.posterUrl = obj.value(QStringLiteral("poster_url")).toString();
        s.backdropUrl = obj.value(QStringLiteral("backdrop_url")).toString();
        s.overview = obj.value(QStringLiteral("overview")).toString();
        s.seasonCount = obj.value(QStringLiteral("season_count")).toInt();
        s.episodeCount = obj.value(QStringLiteral("episode_count")).toInt();
        s.startYear = obj.value(QStringLiteral("start_year")).toString();
        return s;
    }
};

struct TvEpisodeItem {
    int id = 0;
    int accountId = 0;
    int torrentId = 0;
    int fileId = 0;
    QString filename;
    QString shortName;
    qint64 size = 0;
    QString sizeFormatted;
    int seasonNumber = 0;
    int episodeNumber = 0;
    QString episodeTitle;
    QString episodeOverview;
    QString stillUrl;
    int percent = 0;
    bool completed = false;

    static TvEpisodeItem fromJson(const QJsonObject &obj) {
        TvEpisodeItem e;
        e.id = obj.value(QStringLiteral("id")).toInt();
        e.accountId = obj.value(QStringLiteral("account_id")).toInt();
        e.torrentId = obj.value(QStringLiteral("torrent_id")).toInt();
        e.fileId = obj.value(QStringLiteral("file_id")).toInt();
        e.filename = obj.value(QStringLiteral("filename")).toString();
        e.shortName = obj.value(QStringLiteral("short_name")).toString();
        e.size = obj.value(QStringLiteral("size")).toInteger(0);
        e.sizeFormatted = obj.value(QStringLiteral("sizeFormatted")).toString();
        e.seasonNumber = obj.value(QStringLiteral("season_number")).toInt();
        e.episodeNumber = obj.value(QStringLiteral("episode_number")).toInt();
        e.episodeTitle = obj.value(QStringLiteral("episode_title")).toString();
        e.episodeOverview = obj.value(QStringLiteral("episode_overview")).toString();
        e.stillUrl = obj.value(QStringLiteral("still_url")).toString();
        e.percent = obj.value(QStringLiteral("percent")).toInt();
        e.completed = obj.value(QStringLiteral("completed")).toBool();
        return e;
    }
};

struct TvSeasonGroup {
    int seasonNumber = 0;
    QList<TvEpisodeItem> episodes;
};

struct TvShowDetails {
    QString showTitle;
    QString posterUrl;
    QString backdropUrl;
    QString overview;
    int tmdbId = 0;
    QList<TvSeasonGroup> seasons;
};

struct ContinueWatchingItem {
    int accountId = 0;
    int torrentId = 0;
    int fileId = 0;
    QString title;
    QString filename;
    QString mediaType;
    QString showTitle;
    int seasonNumber = 0;
    int episodeNumber = 0;
    QString episodeTitle;
    QString posterUrl;
    QString backdropUrl;
    QString year;
    double positionSeconds = 0.0;
    double durationSeconds = 0.0;
    int percent = 0;
    bool upNext = false;

    static ContinueWatchingItem fromJson(const QJsonObject &obj) {
        ContinueWatchingItem c;
        c.accountId = obj.value(QStringLiteral("account_id")).toInt();
        c.torrentId = obj.value(QStringLiteral("torrent_id")).toInt();
        c.fileId = obj.value(QStringLiteral("file_id")).toInt();
        c.title = obj.value(QStringLiteral("title")).toString();
        c.filename = obj.value(QStringLiteral("filename")).toString();
        c.mediaType = obj.value(QStringLiteral("media_type")).toString();
        c.showTitle = obj.value(QStringLiteral("show_title")).toString();
        c.seasonNumber = obj.value(QStringLiteral("season_number")).toInt();
        c.episodeNumber = obj.value(QStringLiteral("episode_number")).toInt();
        c.episodeTitle = obj.value(QStringLiteral("episode_title")).toString();
        c.posterUrl = obj.value(QStringLiteral("poster_url")).toString();
        c.backdropUrl = obj.value(QStringLiteral("backdrop_url")).toString();
        c.year = obj.value(QStringLiteral("year")).toString();
        c.positionSeconds = obj.value(QStringLiteral("position_seconds")).toDouble(0.0);
        const QJsonValue durVal = obj.value(QStringLiteral("duration_seconds"));
        if (obj.contains(QStringLiteral("duration_seconds")) && !durVal.isNull()) {
            c.durationSeconds = durVal.toDouble(0.0);
        }
        c.percent = obj.value(QStringLiteral("percent")).toInt();
        c.upNext = obj.value(QStringLiteral("up_next")).toBool();
        return c;
    }
};

struct PlaybackProgress {
    double position = 0.0;
    double duration = 0.0;
    bool completed = false;

    static PlaybackProgress fromJson(const QJsonObject &obj) {
        PlaybackProgress p;
        p.position = obj.value(QStringLiteral("position")).toDouble(0.0);
        const QJsonValue durVal = obj.value(QStringLiteral("duration"));
        if (obj.contains(QStringLiteral("duration")) && !durVal.isNull()) {
            p.duration = durVal.toDouble(0.0);
        }
        p.completed = obj.value(QStringLiteral("completed")).toBool(false);
        return p;
    }
};

struct NextEpisodeInfo {
    bool exists = false;
    QString url;
    int accountId = 0;
    int torrentId = 0;
    int fileId = 0;
    QString startTime;
    int seasonNumber = 0;
    int episodeNumber = 0;
    QString filename;
    QString episodeTitle;

    static NextEpisodeInfo fromJson(const QJsonObject &obj) {
        NextEpisodeInfo n;
        const QJsonValue nextVal = obj.value(QStringLiteral("next"));
        if (!nextVal.isObject()) {
            return n;
        }
        const QJsonObject inner = nextVal.toObject();
        const QString url = inner.value(QStringLiteral("url")).toString().trimmed();
        if (url.isEmpty()) {
            return n;
        }
        n.exists = true;
        n.url = url;
        n.accountId = inner.value(QStringLiteral("account_id")).toInt();
        n.torrentId = inner.value(QStringLiteral("torrent_id")).toInt();
        n.fileId = inner.value(QStringLiteral("file_id")).toInt();
        n.startTime = inner.value(QStringLiteral("startTime")).toString(QStringLiteral("00:00"));
        n.seasonNumber = inner.value(QStringLiteral("season_number")).toInt();
        n.episodeNumber = inner.value(QStringLiteral("episode_number")).toInt();
        n.filename = inner.value(QStringLiteral("filename")).toString();
        n.episodeTitle = inner.value(QStringLiteral("episode_title")).toString();
        return n;
    }
};

}
