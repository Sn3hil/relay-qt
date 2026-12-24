#pragma once

#include <QDir>
#include <QNetworkAccessManager>
#include <QNetworkDiskCache>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQmlNetworkAccessManagerFactory>
#include <QStandardPaths>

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
            diskCache->setMaximumCacheSize(512LL * 1024LL * 1024LL); // 512 MiB
            setCache(diskCache);
        }
    }

protected:
    QNetworkReply *createRequest(Operation op,
                                 const QNetworkRequest &originalReq,
                                 QIODevice *outgoingData = nullptr) override {
        if (op == GetOperation && originalReq.url().scheme().startsWith(QLatin1String("http"))) {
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
        return new CachingNetworkAccessManager(cacheDir_, parent);
    }

private:
    QString cacheDir_;
};

} // namespace relay::ui
