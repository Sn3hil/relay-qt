#pragma once

#include <QDir>
#include <QNetworkAccessManager>
#include <QNetworkDiskCache>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQmlNetworkAccessManagerFactory>
#include <QStandardPaths>

#include <atomic>

namespace relay::ui {

/// Forces PreferCache on GET image requests so QML posters/backdrops load instantly from disk cache.
class CachingNetworkAccessManager final : public QNetworkAccessManager {
public:
    explicit CachingNetworkAccessManager(const QString &cacheDir, QObject *parent = nullptr)
        : QNetworkAccessManager(parent) {
        if (!cacheDir.isEmpty()) {
            QDir().mkpath(cacheDir);
            auto *diskCache = new QNetworkDiskCache(this);
            diskCache->setCacheDirectory(cacheDir);
            diskCache->setMaximumCacheSize(512LL * 1024LL * 1024LL);
            setCache(diskCache);
        }
    }

protected:
    QNetworkReply *createRequest(Operation op,
                                 const QNetworkRequest &originalReq,
                                 QIODevice *outgoingData = nullptr) override {
        const QString scheme = originalReq.url().scheme().toLower();
        if (op == GetOperation && (scheme == QLatin1String("http") || scheme == QLatin1String("https"))) {
            QNetworkRequest req(originalReq);
            if (!req.attribute(QNetworkRequest::CacheLoadControlAttribute).isValid()) {
                req.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
                                 QNetworkRequest::PreferCache);
            }
            req.setAttribute(QNetworkRequest::CacheSaveControlAttribute, true);
            return QNetworkAccessManager::createRequest(op, req, outgoingData);
        }
        return QNetworkAccessManager::createRequest(op, originalReq, outgoingData);
    }
};

class DiskCacheNetworkFactory final : public QQmlNetworkAccessManagerFactory {
public:
    explicit DiskCacheNetworkFactory(QString cacheDir = defaultImageCacheDir())
        : cacheDir_(std::move(cacheDir)) {}

    static QString defaultImageCacheDir() {
        const QString base = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        return QDir(base).filePath(QStringLiteral("qml-images"));
    }

    QNetworkAccessManager *create(QObject *parent) override {
        // Only the first instance attaches the shared disk cache directory to prevent
        // concurrent QNetworkDiskCache corruption across multiple threads/instances.
        const bool primary = (instanceCount_.fetch_add(1) == 0);
        return new CachingNetworkAccessManager(primary ? cacheDir_ : QString(), parent);
    }

private:
    QString cacheDir_;
    std::atomic<int> instanceCount_{0};
};

}
