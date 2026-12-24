#include "core/ThumbnailCache.h"
#include "core/Log.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QNetworkRequest>
#include <QPointer>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

namespace relay::core {
namespace {

QString extensionFromUrlPath(const QString &path) {
    const QString lower = path.toLower();
    if (lower.endsWith(QLatin1String(".png"))) return QStringLiteral("png");
    if (lower.endsWith(QLatin1String(".webp"))) return QStringLiteral("webp");
    if (lower.endsWith(QLatin1String(".jpeg")) || lower.endsWith(QLatin1String(".jpg"))) {
        return QStringLiteral("jpg");
    }
    return {};
}

} // namespace

ThumbnailCache::ThumbnailCache(QString cacheDir, QNetworkAccessManager *nam, QObject *parent)
    : QObject(parent)
    , cacheDir_(std::move(cacheDir))
    , nam_(nam) {
    if (cacheDir_.isEmpty()) {
        cacheDir_ = defaultThumbnailsDir();
    }
    QDir().mkpath(cacheDir_);

    if (!nam_) {
        nam_ = new QNetworkAccessManager(this);
        ownsNam_ = true;
    }
}

ThumbnailCache::~ThumbnailCache() {
    if (currentReply_) {
        currentReply_->abort();
        currentReply_->deleteLater();
        currentReply_.clear();
    }
}

QString ThumbnailCache::defaultThumbnailsDir() {
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(appData).filePath(QStringLiteral("thumbnails"));
}

QString ThumbnailCache::hashForUrl(const QUrl &url) {
    const QByteArray normalized = url.toString(QUrl::FullyEncoded).toUtf8();
    return QString::fromLatin1(
        QCryptographicHash::hash(normalized, QCryptographicHash::Sha256).toHex().left(32));
}

QString ThumbnailCache::cachedFilePath(const QUrl &url) const {
    if (cacheDir_.isEmpty() || !url.isValid() || url.isEmpty()) return {};
    const QString hash = hashForUrl(url);
    const QDir dir(cacheDir_);

    const QString preferred = extensionFromUrlPath(url.path());
    QStringList candidates;
    if (!preferred.isEmpty()) {
        candidates << preferred;
    }
    for (const char *ext : {"jpg", "webp", "png"}) {
        const QString s = QLatin1String(ext);
        if (!candidates.contains(s)) {
            candidates << s;
        }
    }

    for (const QString &ext : candidates) {
        const QString path = dir.filePath(hash + QLatin1Char('.') + ext);
        const QFileInfo fi(path);
        if (fi.exists() && fi.isFile() && fi.size() > 0) {
            return path;
        }
    }
    return {};
}

void ThumbnailCache::requestThumbnail(quint64 requestId, const QUrl &url) {
    if (!url.isValid() || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))) {
        emit thumbnailReady(requestId, false, {}, QStringLiteral("Invalid thumbnail URL"));
        return;
    }

    if (const QString existing = cachedFilePath(url); !existing.isEmpty()) {
        emit thumbnailReady(requestId, true, existing, {});
        return;
    }

    if (currentReply_ && inFlightUrl_ == url) {
        inFlightRequestIds_.append(requestId);
        return;
    }

    for (PendingItem &item : pendingQueue_) {
        if (item.url == url) {
            item.requestIds.append(requestId);
            return;
        }
    }

    pendingQueue_.append(PendingItem{url, {requestId}, 0});
    processNext();
}

void ThumbnailCache::cancelRequest(quint64 requestId) {
    inFlightRequestIds_.removeAll(requestId);
    for (int i = pendingQueue_.size() - 1; i >= 0; --i) {
        pendingQueue_[i].requestIds.removeAll(requestId);
        if (pendingQueue_[i].requestIds.isEmpty()) {
            pendingQueue_.removeAt(i);
        }
    }
}

void ThumbnailCache::processNext() {
    if (currentReply_ || pendingQueue_.isEmpty()) return;

    const PendingItem next = pendingQueue_.takeFirst();

    // Another identical URL may have finished between queueing and dequeuing.
    if (const QString existing = cachedFilePath(next.url); !existing.isEmpty()) {
        for (quint64 reqId : next.requestIds) {
            emit thumbnailReady(reqId, true, existing, {});
        }
        QMetaObject::invokeMethod(this, &ThumbnailCache::processNext, Qt::QueuedConnection);
        return;
    }

    inFlightUrl_ = next.url;
    inFlightRequestIds_ = next.requestIds;
    inFlightAttempt_ = next.attempt;

    QNetworkRequest req(next.url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(15000);
    req.setRawHeader("User-Agent", "relay-qt/0.1.0");

    QNetworkReply *reply = nam_->get(req);
    currentReply_ = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QUrl url = inFlightUrl_;
        const QList<quint64> waiters = inFlightRequestIds_;
        const int attempt = inFlightAttempt_;
        inFlightUrl_.clear();
        inFlightRequestIds_.clear();
        inFlightAttempt_ = 0;
        currentReply_.clear();
        reply->deleteLater();

        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QByteArray contentType = reply->header(QNetworkRequest::ContentTypeHeader).toByteArray().toLower();

        QString savedPath;
        QString errMsg;
        bool transient = false;
        if (reply->error() != QNetworkReply::NoError || status < 200 || status >= 300) {
            errMsg = reply->errorString().isEmpty() ? QStringLiteral("HTTP %1").arg(status) : reply->errorString();
            transient = (status == 429 || status >= 500 || status == 0);
        } else if (!looksLikeImage(contentType, body)) {
            errMsg = QStringLiteral("Response is not a valid image");
        } else {
            const QString ext = detectExtension(url, contentType, body);
            const QString targetPath = QDir(cacheDir_).filePath(hashForUrl(url) + QLatin1Char('.') + ext);
            QSaveFile out(targetPath);
            if (out.open(QIODevice::WriteOnly) && out.write(body) == body.size() && out.commit()) {
                savedPath = targetPath;
            } else {
                errMsg = QStringLiteral("Failed to write thumbnail to %1").arg(targetPath);
            }
        }

        if (!savedPath.isEmpty()) {
            for (quint64 reqId : waiters) {
                emit thumbnailReady(reqId, true, savedPath, {});
            }
            QMetaObject::invokeMethod(this, &ThumbnailCache::processNext, Qt::QueuedConnection);
        } else if (transient && attempt == 0 && !waiters.isEmpty()) {
            qCDebug(relayApi) << "Retrying thumbnail fetch after transient failure:" << url.toString() << errMsg;
            pendingQueue_.append(PendingItem{url, waiters, 1});
            QPointer<ThumbnailCache> self(this);
            QTimer::singleShot(700, this, [self]() {
                if (self) self->processNext();
            });
        } else {
            qCDebug(relayApi) << "Thumbnail fetch skipped/failed for" << url.toString() << ":" << errMsg;
            for (quint64 reqId : waiters) {
                emit thumbnailReady(reqId, false, {}, errMsg);
            }
            QMetaObject::invokeMethod(this, &ThumbnailCache::processNext, Qt::QueuedConnection);
        }
    });
}

bool ThumbnailCache::looksLikeImage(const QByteArray &contentType, const QByteArray &data) {
    if (data.size() < 12) return false;
    if (contentType.startsWith("image/")) return true;
    // Magic header fallbacks
    if (data.startsWith("\xFF\xD8\xFF")) return true;                     // JPEG
    if (data.startsWith("\x89PNG\r\n\x1a\n")) return true;                // PNG
    if (data.startsWith("RIFF") && data.mid(8, 4) == "WEBP") return true; // WEBP
    if (data.startsWith("GIF8")) return true;                             // GIF
    return false;
}

QString ThumbnailCache::detectExtension(const QUrl &url,
                                          const QByteArray &contentType,
                                          const QByteArray &data) {
    if (contentType.contains("png") || data.startsWith("\x89PNG\r\n\x1a\n")) {
        return QStringLiteral("png");
    }
    if (contentType.contains("webp") || (data.startsWith("RIFF") && data.mid(8, 4) == "WEBP")) {
        return QStringLiteral("webp");
    }
    const QString fromPath = extensionFromUrlPath(url.path());
    if (!fromPath.isEmpty()) return fromPath;
    return QStringLiteral("jpg");
}

} // namespace relay::core
