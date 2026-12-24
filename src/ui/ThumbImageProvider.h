#pragma once

#include "core/ThumbnailCache.h"

#include <QImage>
#include <QImageReader>
#include <QMetaObject>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QQuickAsyncImageProvider>
#include <QQuickImageResponse>
#include <QQuickTextureFactory>
#include <QRegularExpression>
#include <QRunnable>
#include <QThreadPool>
#include <QUrl>

#include <atomic>

namespace relay::ui {

class ThumbImageResponse final : public QQuickImageResponse {
public:
    ThumbImageResponse(QPointer<relay::core::ThumbnailCache> cache,
                       const QUrl &url,
                       const QSize &requestedSize,
                       double cornerRadiusPx = 0.0,
                       const QSize &roundedTargetSize = {})
        : cache_(cache)
        , url_(url)
        , requestedSize_(requestedSize)
        , cornerRadiusPx_(cornerRadiusPx)
        , roundedTargetSize_(roundedTargetSize) {
        if (!url_.isValid()) {
            finishWithError(QStringLiteral("Invalid thumbnail request"));
            return;
        }

        if (url_.isLocalFile()) {
            decodeLocalFile(url_.toLocalFile());
            return;
        }

        if (!cache_) {
            finishWithError(QStringLiteral("Thumbnail cache unavailable"));
            return;
        }

        const QString cached = cache_->cachedFilePath(url_);
        if (!cached.isEmpty()) {
            decodeLocalFile(cached);
            return;
        }

        requestId_ = cache_->nextRequestId();
        connect(cache_, &relay::core::ThumbnailCache::thumbnailReady, this,
                [this](quint64 reqId, bool ok, const QString &localPath, const QString &err) {
                    if (reqId != requestId_ || canceled_.load()) return;
                    if (!ok || localPath.isEmpty()) {
                        finishWithError(err);
                        return;
                    }
                    decodeLocalFile(localPath);
                },
                Qt::QueuedConnection);

        QMetaObject::invokeMethod(
            cache_,
            [cache = cache_, reqId = requestId_, url = url_]() {
                if (cache) cache->requestThumbnail(reqId, url);
            },
            Qt::QueuedConnection);
    }

    QQuickTextureFactory *textureFactory() const override {
        return !image_.isNull() ? QQuickTextureFactory::textureFactoryForImage(image_) : nullptr;
    }

    QString errorString() const override { return errorString_; }

    void cancel() override {
        if (canceled_.exchange(true)) return;
        if (cache_ && requestId_ > 0) {
            QMetaObject::invokeMethod(
                cache_,
                [cache = cache_, reqId = requestId_]() {
                    if (cache) cache->cancelRequest(reqId);
                },
                Qt::QueuedConnection);
        }
        // Only emit finished() here when no QThreadPool runnable owns completion;
        // if decoding is already running, let its queued completion emit finished().
        if (!decodingInPool_) {
            finishWithError(QStringLiteral("Canceled"));
        }
    }

    static QImage renderRoundedCrop(const QImage &src, const QSize &outSize, double radiusPx) {
        if (src.isNull() || !outSize.isValid() || outSize.isEmpty()) return src;

        QImage canvas(outSize, QImage::Format_ARGB32_Premultiplied);
        canvas.fill(Qt::transparent);

        QPainter painter(&canvas);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

        if (radiusPx > 0.0) {
            QPainterPath clipPath;
            clipPath.addRoundedRect(QRectF(0.0, 0.0, outSize.width(), outSize.height()),
                                    radiusPx, radiusPx);
            painter.setClipPath(clipPath);
        }

        const QSize scaled = src.size().scaled(outSize, Qt::KeepAspectRatioByExpanding);
        const QPointF topLeft((outSize.width() - scaled.width()) * 0.5,
                              (outSize.height() - scaled.height()) * 0.5);
        painter.drawImage(QRectF(topLeft, scaled), src);
        painter.end();
        return canvas;
    }

private:
    void finishWithError(const QString &err) {
        if (finishedEmitted_.exchange(true)) return;
        errorString_ = err;
        emit finished();
    }

    void decodeLocalFile(const QString &localPath) {
        decodingInPool_ = true;
        QSize targetSize = requestedSize_;
        if ((!targetSize.isValid() || targetSize.isEmpty()) && roundedTargetSize_.isValid()) {
            targetSize = roundedTargetSize_;
        }
        const QSize roundSize = roundedTargetSize_;
        const double radius = cornerRadiusPx_;

        auto *task = QRunnable::create([this, localPath, targetSize, roundSize, radius]() {
            if (canceled_.load()) {
                QMetaObject::invokeMethod(
                    this,
                    [this]() { finishWithError(QStringLiteral("Canceled")); },
                    Qt::QueuedConnection);
                return;
            }

            QImageReader reader(localPath);
            reader.setAutoTransform(true);

            const QSize desired = roundSize.isValid() && !roundSize.isEmpty() ? roundSize : targetSize;
            if (desired.isValid() && desired.width() > 0 && desired.height() > 0) {
                const QSize orig = reader.size();
                if (orig.isValid() && (orig.width() > desired.width() || orig.height() > desired.height())) {
                    const Qt::AspectRatioMode mode =
                        (roundSize.isValid() && !roundSize.isEmpty()) ? Qt::KeepAspectRatioByExpanding
                                                                      : Qt::KeepAspectRatio;
                    reader.setScaledSize(orig.scaled(desired, mode));
                }
            }

            QImage decoded = reader.read();
            const QString readErr = decoded.isNull() ? reader.errorString() : QString();
            if (!decoded.isNull() && radius > 0.0 && roundSize.isValid() && !roundSize.isEmpty()) {
                decoded = renderRoundedCrop(decoded, roundSize, radius);
            }

            QMetaObject::invokeMethod(
                this,
                [this, decoded = std::move(decoded), readErr]() mutable {
                    if (canceled_.load()) {
                        finishWithError(QStringLiteral("Canceled"));
                        return;
                    }
                    if (finishedEmitted_.exchange(true)) return;
                    image_ = std::move(decoded);
                    errorString_ = readErr;
                    emit finished();
                },
                Qt::QueuedConnection);
        });
        QThreadPool::globalInstance()->start(task);
    }

    QPointer<relay::core::ThumbnailCache> cache_;
    QUrl url_;
    QSize requestedSize_;
    double cornerRadiusPx_ = 0.0;
    QSize roundedTargetSize_;
    quint64 requestId_ = 0;
    bool decodingInPool_ = false;
    QImage image_;
    QString errorString_;
    std::atomic<bool> canceled_{false};
    std::atomic<bool> finishedEmitted_{false};
};

/// Exposes Sequential Disk-Cached Thumbnails to QML as:
///   `image://thumb/<percentEncodedUrl>` or
///   `image://thumb/r=<radiusPx>,w=<w>,h=<h>/<percentEncodedUrl>`
class ThumbImageProvider final : public QQuickAsyncImageProvider {
public:
    explicit ThumbImageProvider(relay::core::ThumbnailCache *cache)
        : cache_(cache) {}

    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override {
        double radiusPx = 0.0;
        QSize roundedSize;
        QString encodedUrl = id;

        static const QRegularExpression kPrefix(
            QStringLiteral("^r=([0-9]+(?:\\.[0-9]+)?),w=([0-9]+),h=([0-9]+)/(.*)$"));
        const QRegularExpressionMatch m = kPrefix.match(id);
        if (m.hasMatch()) {
            radiusPx = m.captured(1).toDouble();
            roundedSize = QSize(m.captured(2).toInt(), m.captured(3).toInt());
            encodedUrl = m.captured(4);
        }

        const QUrl url(QUrl::fromPercentEncoding(encodedUrl.toUtf8()));
        return new ThumbImageResponse(cache_, url, requestedSize, radiusPx, roundedSize);
    }

private:
    QPointer<relay::core::ThumbnailCache> cache_;
};

} // namespace relay::ui
