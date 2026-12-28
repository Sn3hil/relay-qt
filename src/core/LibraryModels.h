#pragma once

#include "core/RelayTypes.h"

#include <QAbstractListModel>
#include <QList>
#include <QString>

namespace relay::core {

struct MovieGroup {
    QString groupKey;
    QString title;
    QString year;
    int tmdbId = 0;
    QString posterUrl;
    QString backdropUrl;
    QString overview;
    QList<MovieItem> versions;
};

class MovieListModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchQueryChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        GroupKeyRole = Qt::UserRole + 1,
        TitleRole,
        YearRole,
        TmdbIdRole,
        PosterUrlRole,
        BackdropUrlRole,
        OverviewRole,
        VersionCountRole,
        PercentRole,
        CompletedRole,
        PrimaryAccountIdRole,
        PrimaryTorrentIdRole,
        PrimaryFileIdRole,
        SizeFormattedRole,
    };

    explicit MovieListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setItems(const QList<MovieItem> &items);
    QString searchQuery() const { return searchQuery_; }
    void setSearchQuery(const QString &query);

    const QList<MovieGroup> &allGroups() const { return allGroups_; }
    QList<MovieItem> versionsForGroup(int row) const;
    Q_INVOKABLE QVariantMap get(int row) const;
    Q_INVOKABLE QVariantMap getByGroupKey(const QString &groupKey) const;
    QList<MovieItem> versionsForGroupKey(const QString &groupKey) const;

signals:
    void searchQueryChanged();
    void countChanged();

private:
    void rebuildFiltered();

    QList<MovieGroup> allGroups_;
    QList<MovieGroup> filtered_;
    QString searchQuery_;
};

class TvShowListModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchQueryChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        ShowTitleRole = Qt::UserRole + 1,
        TmdbIdRole,
        PosterUrlRole,
        BackdropUrlRole,
        OverviewRole,
        SeasonCountRole,
        EpisodeCountRole,
        StartYearRole,
    };

    explicit TvShowListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setShows(const QList<TvShowSummary> &shows);
    QString searchQuery() const { return searchQuery_; }
    void setSearchQuery(const QString &query);
    const QList<TvShowSummary> &allShows() const { return allShows_; }
    Q_INVOKABLE QVariantMap get(int row) const;

signals:
    void searchQueryChanged();
    void countChanged();

private:
    void rebuildFiltered();

    QList<TvShowSummary> allShows_;
    QList<TvShowSummary> filtered_;
    QString searchQuery_;
};

struct TvEpisodeGroup {
    int seasonNumber = 0;
    int episodeNumber = 0;
    QString episodeTitle;
    QString episodeOverview;
    QString stillUrl;
    QList<TvEpisodeItem> versions;
};

class TvEpisodeListModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int activeSeason READ activeSeason WRITE setActiveSeason NOTIFY activeSeasonChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        AccountIdRole = Qt::UserRole + 1,
        TorrentIdRole,
        FileIdRole,
        SeasonNumberRole,
        EpisodeNumberRole,
        EpisodeTitleRole,
        EpisodeOverviewRole,
        StillUrlRole,
        FilenameRole,
        SizeFormattedRole,
        PercentRole,
        CompletedRole,
        VersionCountRole,
    };

    explicit TvEpisodeListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setShowDetails(const TvShowDetails &details);
    const TvShowDetails &showDetails() const { return details_; }
    QList<int> availableSeasons() const;
    int activeSeason() const { return activeSeason_; }
    void setActiveSeason(int seasonNumber);
    QList<TvEpisodeItem> versionsForRow(int row) const;
    Q_INVOKABLE QVariantMap get(int row) const;

signals:
    void activeSeasonChanged();
    void countChanged();

private:
    void rebuildEpisodesForActiveSeason();

    TvShowDetails details_;
    int activeSeason_ = 0;
    QList<TvEpisodeGroup> visibleEpisodes_;
};

class ContinueWatchingModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        AccountIdRole = Qt::UserRole + 1,
        TorrentIdRole,
        FileIdRole,
        TitleRole,
        FilenameRole,
        MediaTypeRole,
        ShowTitleRole,
        SeasonNumberRole,
        EpisodeNumberRole,
        EpisodeTitleRole,
        PosterUrlRole,
        BackdropUrlRole,
        YearRole,
        PositionSecondsRole,
        DurationSecondsRole,
        PercentRole,
        UpNextRole,
    };

    explicit ContinueWatchingModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setItems(const QList<ContinueWatchingItem> &items);
    const QList<ContinueWatchingItem> &items() const { return items_; }

signals:
    void countChanged();

private:
    QList<ContinueWatchingItem> items_;
};

}
