#pragma once

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QString>
#include <QUrl>

#include <atomic>

namespace relay::core {

/// Sequential disk-backed thumbnail/poster cache storing hashed images under ~/.local/share/relay-qt/thumbnails/.
class ThumbnailCache final : public QObject {
    Q_OBJECT

public:
    explicit ThumbnailCache(QString cacheDir = defaultThumbnailsDir(),
                            QNetworkAccessManager *nam = nullptr,
                            QObject *parent = nullptr);
    ~ThumbnailCache() override;

    static QString defaultThumbnailsDir();
    static QString hashForUrl(const QUrl &url);

    QString cacheDirectory() const { return cacheDir_; }

    /// Thread-safe synchronous check for a cached local image file. Returns empty string on miss.
    QString cachedFilePath(const QUrl &url) const;

    quint64 nextRequestId() { return ++nextId_; }
    Q_INVOKABLE void requestThumbnail(quint64 requestId, const QUrl &url);
    Q_INVOKABLE void cancelRequest(quint64 requestId);

    int pendingCount() const { return pendingQueue_.size(); }
    bool isFetching() const { return currentReply_ != nullptr; }

signals:
    void thumbnailReady(quint64 requestId, bool ok, const QString &localFilePath, const QString &error);

private:
    struct PendingItem {
        QUrl url;
        QList<quint64> requestIds;
        int attempt = 0;
    };

    void processNext();
    static QString detectExtension(const QUrl &url, const QByteArray &contentType, const QByteArray &data);
    static bool looksLikeImage(const QByteArray &contentType, const QByteArray &data);

    QString cacheDir_;
    QNetworkAccessManager *nam_ = nullptr;
    bool ownsNam_ = false;
    std::atomic<quint64> nextId_{0};

    QList<PendingItem> pendingQueue_;
    QUrl inFlightUrl_;
    QList<quint64> inFlightRequestIds_;
    int inFlightAttempt_ = 0;
    QPointer<QNetworkReply> currentReply_;
};

} // namespace relay::core
