#pragma once

#include "core/ThumbnailCache.h"

#include <QImage>
#include <QImageReader>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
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

#include <algorithm>
#include <atomic>
#include <memory>

namespace relay::ui {

class ThumbImageResponse final : public QQuickImageResponse {
public:
    ThumbImageResponse(QPointer<relay::core::ThumbnailCache> cache,
                       const QUrl &url,
                       const QSize &requestedSize,
                       double cornerRadiusPx = 0.0,
                       const QSize &roundedTargetSize = {})
        : cache_(std::move(cache))
        , url_(url)
        , requestedSize_(requestedSize)
        , cornerRadiusPx_(cornerRadiusPx)
        , roundedTargetSize_(roundedTargetSize)
        , state_(std::make_shared<SharedState>()) {
        state_->owner = this;

        if (!url_.isValid()) {
            scheduleError(QStringLiteral("Invalid thumbnail request"));
            return;
        }

        if (url_.isLocalFile()) {
            decodeLocalFile(url_.toLocalFile());
            return;
        }

        if (!cache_) {
            scheduleError(QStringLiteral("Thumbnail cache unavailable"));
            return;
        }

        const QString cached = cache_->cachedFilePath(url_);
        if (!cached.isEmpty()) {
            decodeLocalFile(cached);
            return;
        }

        requestId_ = cache_->nextRequestId();
        cacheConn_ = connect(
            cache_, &relay::core::ThumbnailCache::thumbnailReady, this,
            [this](quint64 reqId, bool ok, const QString &localPath, const QString &err) {
                if (reqId != requestId_) return;
                disconnect(cacheConn_);
                if (state_->canceled.load()) return;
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

    ~ThumbImageResponse() override {
        state_->canceled.store(true);
        disconnect(cacheConn_);
        QMutexLocker locker(&state_->mutex);
        state_->owner = nullptr;
    }

    QQuickTextureFactory *textureFactory() const override {
        return !image_.isNull() ? QQuickTextureFactory::textureFactoryForImage(image_) : nullptr;
    }

    QString errorString() const override {
        QMutexLocker locker(&state_->mutex);
        return state_->errorString;
    }

    void cancel() override {
        if (state_->canceled.exchange(true)) return;
        disconnect(cacheConn_);
        if (cache_ && requestId_ > 0) {
            QMetaObject::invokeMethod(
                cache_,
                [cache = cache_, reqId = requestId_]() {
                    if (cache) cache->cancelRequest(reqId);
                },
                Qt::QueuedConnection);
        }
        bool started = false;
        {
            QMutexLocker locker(&state_->mutex);
            started = state_->decodingInPool;
        }
        if (!started) {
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
        // Preserve the top edge for landscape stills/covers so heads and titles are never cropped.
        const double vBias = (outSize.width() > outSize.height()) ? 0.0 : 0.25;
        const QPointF topLeft((outSize.width() - scaled.width()) * 0.5,
                              (outSize.height() - scaled.height()) * vBias);
        painter.drawImage(QRectF(topLeft, scaled), src);
        painter.end();
        return canvas;
    }

private:
    struct SharedState {
        QMutex mutex;
        ThumbImageResponse *owner = nullptr;
        bool decodingInPool = false;
        QString errorString;
        std::atomic<bool> canceled{false};
        std::atomic<bool> finishedEmitted{false};
    };

    // Defer finished() out of the constructor so Qt Quick connects its slot first.
    void scheduleError(const QString &err) {
        auto state = state_;
        QMetaObject::invokeMethod(
            this,
            [state, err]() {
                QMutexLocker locker(&state->mutex);
                if (!state->owner || state->finishedEmitted.exchange(true)) return;
                state->errorString = err;
                ThumbImageResponse *owner = state->owner;
                locker.unlock();
                emit owner->finished();
            },
            Qt::QueuedConnection);
    }

    void finishWithError(const QString &err) {
        if (state_->finishedEmitted.exchange(true)) return;
        {
            QMutexLocker locker(&state_->mutex);
            state_->errorString = err;
        }
        emit finished();
    }

    void decodeLocalFile(const QString &localPath) {
        {
            QMutexLocker locker(&state_->mutex);
            if (state_->canceled.load()) {
                locker.unlock();
                finishWithError(QStringLiteral("Canceled"));
                return;
            }
            state_->decodingInPool = true;
        }

        QSize targetSize = requestedSize_;
        if ((!targetSize.isValid() || targetSize.isEmpty()) && roundedTargetSize_.isValid()) {
            targetSize = roundedTargetSize_;
        }
        const QSize roundSize = roundedTargetSize_;
        const double radius = cornerRadiusPx_;
        auto state = state_;

        auto *task = QRunnable::create([state, localPath, targetSize, roundSize, radius]() {
            auto deliver = [&state](QImage img, const QString &err, bool canceled) {
                QMutexLocker locker(&state->mutex);
                if (!state->owner || state->finishedEmitted.exchange(true)) return;
                state->errorString = canceled ? QStringLiteral("Canceled") : err;
                ThumbImageResponse *owner = state->owner;
                QMetaObject::invokeMethod(
                    owner,
                    [state, owner, img = std::move(img), canceled]() mutable {
                        if (!canceled) {
                            owner->image_ = std::move(img);
                        }
                        emit owner->finished();
                    },
                    Qt::QueuedConnection);
            };

            if (state->canceled.load()) {
                deliver({}, {}, true);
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

            deliver(std::move(decoded), readErr, state->canceled.load());
        });
        QThreadPool::globalInstance()->start(task);
    }

    QPointer<relay::core::ThumbnailCache> cache_;
    QMetaObject::Connection cacheConn_;
    QUrl url_;
    QSize requestedSize_;
    double cornerRadiusPx_ = 0.0;
    QSize roundedTargetSize_;
    quint64 requestId_ = 0;
    QImage image_;
    std::shared_ptr<SharedState> state_;
};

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
            const int w = std::clamp(m.captured(2).toInt(), 1, 4096);
            const int h = std::clamp(m.captured(3).toInt(), 1, 4096);
            roundedSize = QSize(w, h);
            encodedUrl = m.captured(4);
        }

        const QUrl url(QUrl::fromPercentEncoding(encodedUrl.toUtf8()));
        QPointer<relay::core::ThumbnailCache> cacheCopy;
        {
            QMutexLocker locker(&cacheMutex_);
            cacheCopy = cache_;
        }
        return new ThumbImageResponse(cacheCopy, url, requestedSize, radiusPx, roundedSize);
    }

private:
    QMutex cacheMutex_;
    QPointer<relay::core::ThumbnailCache> cache_;
};

}
