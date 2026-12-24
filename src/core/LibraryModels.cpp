#include "core/LibraryModels.h"

#include <QHash>

namespace relay::core {
namespace {

template <typename T, typename Pred>
void filterByQuery(const QList<T> &source, const QString &query, Pred &&matches, QList<T> &out) {
    out.clear();
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        out = source;
        return;
    }
    for (const T &item : source) {
        if (matches(item, trimmed)) {
            out.append(item);
        }
    }
}

QString movieGroupKey(const MovieItem &item) {
    if (item.tmdbId > 0) {
        return QStringLiteral("tmdb:%1").arg(item.tmdbId);
    }
    return QStringLiteral("title:%1|%2").arg(item.title.toLower(), item.year);
}

} // namespace

// ---------------------------------------------------------------------------
// MovieListModel
// ---------------------------------------------------------------------------
MovieListModel::MovieListModel(QObject *parent)
    : QAbstractListModel(parent) {}

int MovieListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : filtered_.size();
}

QVariant MovieListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= filtered_.size()) {
        return {};
    }
    const MovieGroup &g = filtered_.at(index.row());
    const MovieItem &primary = g.versions.first();
    switch (role) {
    case GroupKeyRole:         return g.groupKey;
    case TitleRole:            return g.title;
    case YearRole:             return g.year;
    case TmdbIdRole:           return g.tmdbId;
    case PosterUrlRole:        return g.posterUrl;
    case BackdropUrlRole:      return g.backdropUrl;
    case OverviewRole:         return g.overview;
    case VersionCountRole:     return g.versions.size();
    case PercentRole:          return primary.percent;
    case CompletedRole:        return primary.completed;
    case PrimaryAccountIdRole: return primary.accountId;
    case PrimaryTorrentIdRole: return primary.torrentId;
    case PrimaryFileIdRole:    return primary.fileId;
    }
    return {};
}

QHash<int, QByteArray> MovieListModel::roleNames() const {
    return {
        {GroupKeyRole, "groupKey"},
        {TitleRole, "title"},
        {YearRole, "year"},
        {TmdbIdRole, "tmdbId"},
        {PosterUrlRole, "posterUrl"},
        {BackdropUrlRole, "backdropUrl"},
        {OverviewRole, "overview"},
        {VersionCountRole, "versionCount"},
        {PercentRole, "percent"},
        {CompletedRole, "completed"},
        {PrimaryAccountIdRole, "primaryAccountId"},
        {PrimaryTorrentIdRole, "primaryTorrentId"},
        {PrimaryFileIdRole, "primaryFileId"},
    };
}

void MovieListModel::setItems(const QList<MovieItem> &items) {
    allGroups_.clear();
    QHash<QString, int> keyToIndex;

    for (const MovieItem &item : items) {
        const QString key = movieGroupKey(item);
        const auto it = keyToIndex.constFind(key);
        if (it != keyToIndex.constEnd()) {
            allGroups_[it.value()].versions.append(item);
            continue;
        }

        MovieGroup g;
        g.groupKey = key;
        g.title = item.title;
        g.year = item.year;
        g.tmdbId = item.tmdbId;
        g.posterUrl = item.posterUrl;
        g.backdropUrl = item.backdropUrl;
        g.overview = item.overview;
        g.versions.append(item);
        keyToIndex.insert(key, allGroups_.size());
        allGroups_.append(g);
    }

    rebuildFiltered();
}

void MovieListModel::setSearchQuery(const QString &query) {
    if (searchQuery_ == query) return;
    searchQuery_ = query;
    emit searchQueryChanged();
    rebuildFiltered();
}

QList<MovieItem> MovieListModel::versionsForGroup(int row) const {
    if (row < 0 || row >= filtered_.size()) return {};
    return filtered_.at(row).versions;
}

QVariantMap MovieListModel::get(int row) const {
    if (row < 0 || row >= filtered_.size()) return {};
    const MovieGroup &g = filtered_.at(row);
    const MovieItem &p = g.versions.first();
    return {
        {QStringLiteral("groupKey"), g.groupKey},
        {QStringLiteral("title"), g.title},
        {QStringLiteral("year"), g.year},
        {QStringLiteral("tmdbId"), g.tmdbId},
        {QStringLiteral("posterUrl"), g.posterUrl},
        {QStringLiteral("backdropUrl"), g.backdropUrl},
        {QStringLiteral("overview"), g.overview},
        {QStringLiteral("versionCount"), static_cast<int>(g.versions.size())},
        {QStringLiteral("percent"), p.percent},
        {QStringLiteral("completed"), p.completed},
        {QStringLiteral("primaryAccountId"), p.accountId},
        {QStringLiteral("primaryTorrentId"), p.torrentId},
        {QStringLiteral("primaryFileId"), p.fileId},
    };
}

int MovieListModel::rowForGroupKey(const QString &groupKey) const {
    for (int i = 0; i < filtered_.size(); ++i) {
        if (filtered_.at(i).groupKey == groupKey) return i;
    }
    return -1;
}

QVariantMap MovieListModel::getByGroupKey(const QString &groupKey) const {
    for (const MovieGroup &g : allGroups_) {
        if (g.groupKey == groupKey) {
            const MovieItem &p = g.versions.first();
            return {
                {QStringLiteral("groupKey"), g.groupKey},
                {QStringLiteral("title"), g.title},
                {QStringLiteral("year"), g.year},
                {QStringLiteral("tmdbId"), g.tmdbId},
                {QStringLiteral("posterUrl"), g.posterUrl},
                {QStringLiteral("backdropUrl"), g.backdropUrl},
                {QStringLiteral("overview"), g.overview},
                {QStringLiteral("versionCount"), static_cast<int>(g.versions.size())},
                {QStringLiteral("percent"), p.percent},
                {QStringLiteral("completed"), p.completed},
                {QStringLiteral("primaryAccountId"), p.accountId},
                {QStringLiteral("primaryTorrentId"), p.torrentId},
                {QStringLiteral("primaryFileId"), p.fileId},
            };
        }
    }
    return {};
}

QList<MovieItem> MovieListModel::versionsForGroupKey(const QString &groupKey) const {
    for (const MovieGroup &g : allGroups_) {
        if (g.groupKey == groupKey) return g.versions;
    }
    return {};
}

void MovieListModel::rebuildFiltered() {
    beginResetModel();
    filterByQuery(
        allGroups_,
        searchQuery_,
        [](const MovieGroup &g, const QString &q) {
            return g.title.contains(q, Qt::CaseInsensitive) || g.year.contains(q, Qt::CaseInsensitive);
        },
        filtered_);
    endResetModel();
    emit countChanged();
}

// ---------------------------------------------------------------------------
// TvShowListModel
// ---------------------------------------------------------------------------
TvShowListModel::TvShowListModel(QObject *parent)
    : QAbstractListModel(parent) {}

int TvShowListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : filtered_.size();
}

QVariant TvShowListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= filtered_.size()) {
        return {};
    }
    const TvShowSummary &s = filtered_.at(index.row());
    switch (role) {
    case ShowTitleRole:    return s.showTitle;
    case TmdbIdRole:       return s.tmdbId;
    case PosterUrlRole:    return s.posterUrl;
    case BackdropUrlRole:  return s.backdropUrl;
    case OverviewRole:     return s.overview;
    case SeasonCountRole:  return s.seasonCount;
    case EpisodeCountRole: return s.episodeCount;
    case StartYearRole:    return s.startYear;
    }
    return {};
}

QHash<int, QByteArray> TvShowListModel::roleNames() const {
    return {
        {ShowTitleRole, "showTitle"},
        {TmdbIdRole, "tmdbId"},
        {PosterUrlRole, "posterUrl"},
        {BackdropUrlRole, "backdropUrl"},
        {OverviewRole, "overview"},
        {SeasonCountRole, "seasonCount"},
        {EpisodeCountRole, "episodeCount"},
        {StartYearRole, "startYear"},
    };
}

void TvShowListModel::setShows(const QList<TvShowSummary> &shows) {
    allShows_ = shows;
    rebuildFiltered();
}

void TvShowListModel::setSearchQuery(const QString &query) {
    if (searchQuery_ == query) return;
    searchQuery_ = query;
    emit searchQueryChanged();
    rebuildFiltered();
}

QVariantMap TvShowListModel::get(int row) const {
    if (row < 0 || row >= filtered_.size()) return {};
    const TvShowSummary &s = filtered_.at(row);
    return {
        {QStringLiteral("showTitle"), s.showTitle},
        {QStringLiteral("tmdbId"), s.tmdbId},
        {QStringLiteral("posterUrl"), s.posterUrl},
        {QStringLiteral("backdropUrl"), s.backdropUrl},
        {QStringLiteral("overview"), s.overview},
        {QStringLiteral("seasonCount"), s.seasonCount},
        {QStringLiteral("episodeCount"), s.episodeCount},
        {QStringLiteral("startYear"), s.startYear},
    };
}

void TvShowListModel::rebuildFiltered() {
    beginResetModel();
    filterByQuery(
        allShows_,
        searchQuery_,
        [](const TvShowSummary &s, const QString &q) {
            return s.showTitle.contains(q, Qt::CaseInsensitive) || s.startYear.contains(q, Qt::CaseInsensitive);
        },
        filtered_);
    endResetModel();
    emit countChanged();
}

// ---------------------------------------------------------------------------
// TvEpisodeListModel
// ---------------------------------------------------------------------------
TvEpisodeListModel::TvEpisodeListModel(QObject *parent)
    : QAbstractListModel(parent) {}

int TvEpisodeListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : visibleEpisodes_.size();
}

QVariant TvEpisodeListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= visibleEpisodes_.size()) {
        return {};
    }
    const TvEpisodeItem &e = visibleEpisodes_.at(index.row());
    switch (role) {
    case AccountIdRole:       return e.accountId;
    case TorrentIdRole:       return e.torrentId;
    case FileIdRole:          return e.fileId;
    case SeasonNumberRole:    return e.seasonNumber;
    case EpisodeNumberRole:   return e.episodeNumber;
    case EpisodeTitleRole:    return e.episodeTitle;
    case EpisodeOverviewRole: return e.episodeOverview;
    case StillUrlRole:        return e.stillUrl;
    case FilenameRole:        return e.filename;
    case SizeFormattedRole:   return e.sizeFormatted;
    case PercentRole:         return e.percent;
    case CompletedRole:       return e.completed;
    }
    return {};
}

QHash<int, QByteArray> TvEpisodeListModel::roleNames() const {
    return {
        {AccountIdRole, "accountId"},
        {TorrentIdRole, "torrentId"},
        {FileIdRole, "fileId"},
        {SeasonNumberRole, "seasonNumber"},
        {EpisodeNumberRole, "episodeNumber"},
        {EpisodeTitleRole, "episodeTitle"},
        {EpisodeOverviewRole, "episodeOverview"},
        {StillUrlRole, "stillUrl"},
        {FilenameRole, "filename"},
        {SizeFormattedRole, "sizeFormatted"},
        {PercentRole, "percent"},
        {CompletedRole, "completed"},
    };
}

void TvEpisodeListModel::setShowDetails(const TvShowDetails &details) {
    details_ = details;
    activeSeason_ = details_.seasons.isEmpty() ? 0 : details_.seasons.first().seasonNumber;
    emit activeSeasonChanged();
    rebuildEpisodesForActiveSeason();
}

QList<int> TvEpisodeListModel::availableSeasons() const {
    QList<int> out;
    out.reserve(details_.seasons.size());
    for (const auto &s : details_.seasons) {
        out.append(s.seasonNumber);
    }
    return out;
}

void TvEpisodeListModel::setActiveSeason(int seasonNumber) {
    if (activeSeason_ == seasonNumber) return;
    activeSeason_ = seasonNumber;
    emit activeSeasonChanged();
    rebuildEpisodesForActiveSeason();
}

QVariantMap TvEpisodeListModel::get(int row) const {
    if (row < 0 || row >= visibleEpisodes_.size()) return {};
    const TvEpisodeItem &e = visibleEpisodes_.at(row);
    return {
        {QStringLiteral("accountId"), e.accountId},
        {QStringLiteral("torrentId"), e.torrentId},
        {QStringLiteral("fileId"), e.fileId},
        {QStringLiteral("seasonNumber"), e.seasonNumber},
        {QStringLiteral("episodeNumber"), e.episodeNumber},
        {QStringLiteral("episodeTitle"), e.episodeTitle},
        {QStringLiteral("episodeOverview"), e.episodeOverview},
        {QStringLiteral("stillUrl"), e.stillUrl},
        {QStringLiteral("filename"), e.filename},
        {QStringLiteral("sizeFormatted"), e.sizeFormatted},
        {QStringLiteral("percent"), e.percent},
        {QStringLiteral("completed"), e.completed},
    };
}

void TvEpisodeListModel::rebuildEpisodesForActiveSeason() {
    beginResetModel();
    visibleEpisodes_.clear();
    for (const auto &s : details_.seasons) {
        if (s.seasonNumber == activeSeason_) {
            visibleEpisodes_ = s.episodes;
            break;
        }
    }
    endResetModel();
    emit countChanged();
}

// ---------------------------------------------------------------------------
// ContinueWatchingModel
// ---------------------------------------------------------------------------
ContinueWatchingModel::ContinueWatchingModel(QObject *parent)
    : QAbstractListModel(parent) {}

int ContinueWatchingModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : items_.size();
}

QVariant ContinueWatchingModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= items_.size()) {
        return {};
    }
    const ContinueWatchingItem &c = items_.at(index.row());
    switch (role) {
    case AccountIdRole:       return c.accountId;
    case TorrentIdRole:       return c.torrentId;
    case FileIdRole:          return c.fileId;
    case TitleRole:           return c.title;
    case FilenameRole:        return c.filename;
    case MediaTypeRole:       return c.mediaType;
    case ShowTitleRole:       return c.showTitle;
    case SeasonNumberRole:    return c.seasonNumber;
    case EpisodeNumberRole:   return c.episodeNumber;
    case EpisodeTitleRole:    return c.episodeTitle;
    case PosterUrlRole:       return c.posterUrl;
    case BackdropUrlRole:     return c.backdropUrl;
    case YearRole:            return c.year;
    case PositionSecondsRole: return c.positionSeconds;
    case DurationSecondsRole: return c.durationSeconds;
    case PercentRole:         return c.percent;
    case UpNextRole:          return c.upNext;
    }
    return {};
}

QHash<int, QByteArray> ContinueWatchingModel::roleNames() const {
    return {
        {AccountIdRole, "accountId"},
        {TorrentIdRole, "torrentId"},
        {FileIdRole, "fileId"},
        {TitleRole, "title"},
        {FilenameRole, "filename"},
        {MediaTypeRole, "mediaType"},
        {ShowTitleRole, "showTitle"},
        {SeasonNumberRole, "seasonNumber"},
        {EpisodeNumberRole, "episodeNumber"},
        {EpisodeTitleRole, "episodeTitle"},
        {PosterUrlRole, "posterUrl"},
        {BackdropUrlRole, "backdropUrl"},
        {YearRole, "year"},
        {PositionSecondsRole, "positionSeconds"},
        {DurationSecondsRole, "durationSeconds"},
        {PercentRole, "percent"},
        {UpNextRole, "upNext"},
    };
}

void ContinueWatchingModel::setItems(const QList<ContinueWatchingItem> &items) {
    beginResetModel();
    items_ = items;
    endResetModel();
    emit countChanged();
}

} // namespace relay::core
