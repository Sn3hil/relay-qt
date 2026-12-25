#pragma once

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

#include <atomic>

namespace relay::core {

class ThumbnailCache final : public QObject {
    Q_OBJECT

public:
    explicit ThumbnailCache(QString cacheDir = defaultThumbnailsDir(),
                            QNetworkAccessManager *nam = nullptr,
                            QObject *parent = nullptr);
    ~ThumbnailCache() override;

    static QString defaultThumbnailsDir();
    static QString hashForUrl(const QUrl &url);

    QString cachedFilePath(const QUrl &url) const;

    quint64 nextRequestId() { return ++nextId_; }
    Q_INVOKABLE void requestThumbnail(quint64 requestId, const QUrl &url);
    Q_INVOKABLE void cancelRequest(quint64 requestId);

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
    static bool looksLikeImage(const QByteArray &data);

    QString cacheDir_;
    QNetworkAccessManager *nam_ = nullptr;
    std::atomic<quint64> nextId_{0};

    QList<PendingItem> pendingQueue_;
    QUrl inFlightUrl_;
    QList<quint64> inFlightRequestIds_;
    int inFlightAttempt_ = 0;
    QPointer<QNetworkReply> currentReply_;
};

}
