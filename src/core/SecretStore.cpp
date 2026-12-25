#include "core/SecretStore.h"

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QSaveFile>
#include <QStandardPaths>

namespace relay::core {
namespace {

constexpr QFileDevice::Permissions kOwnerOnlyFilePerms =
    QFileDevice::ReadOwner | QFileDevice::WriteOwner;
constexpr QFileDevice::Permissions kOwnerOnlyDirPerms =
    QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;

}

FileSecretStore::FileSecretStore(QString filePath)
    : filePath_(std::move(filePath)) {}

QString FileSecretStore::defaultFilePath() {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dir.isEmpty()) {
        dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    }
    return QDir(dir).filePath(QStringLiteral("secrets.json"));
}

std::optional<QString> FileSecretStore::readSecret(const QString &key, QString *errorOut) {
    if (errorOut) errorOut->clear();
    QMutexLocker locker(&mutex_);

    QHash<QString, QString> secrets;
    if (!loadAll(secrets, errorOut)) {
        return std::nullopt;
    }
    const auto it = secrets.constFind(key);
    if (it == secrets.constEnd()) {
        return std::nullopt;
    }
    return it.value();
}

bool FileSecretStore::writeSecret(const QString &key, const QString &value, QString *errorOut) {
    if (errorOut) errorOut->clear();
    QMutexLocker locker(&mutex_);

    QHash<QString, QString> secrets;
    if (!loadAll(secrets, errorOut)) {
        return false;
    }
    secrets.insert(key, value);
    return saveAll(secrets, errorOut);
}

bool FileSecretStore::deleteSecret(const QString &key, QString *errorOut) {
    if (errorOut) errorOut->clear();
    QMutexLocker locker(&mutex_);

    if (!QFile::exists(filePath_)) {
        return true;
    }

    QHash<QString, QString> secrets;
    if (!loadAll(secrets, errorOut)) {
        return false;
    }
    if (!secrets.contains(key)) {
        return true;
    }
    secrets.remove(key);
    if (secrets.isEmpty()) {
        if (!QFile::remove(filePath_)) {
            if (errorOut) {
                *errorOut = QStringLiteral("Failed to remove empty secret store '%1'").arg(filePath_);
            }
            return false;
        }
        return true;
    }
    return saveAll(secrets, errorOut);
}

bool FileSecretStore::loadAll(QHash<QString, QString> &out, QString *errorOut) const {
    out.clear();
    QFile file(filePath_);
    if (!file.exists()) {
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to read secret store: %1").arg(file.errorString());
        }
        return false;
    }

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Corrupt secret store JSON: %1").arg(parseErr.errorString());
        }
        return false;
    }

    const QJsonObject obj = doc.object();
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        if (it.value().isString()) {
            out.insert(it.key(), it.value().toString());
        }
    }
    return true;
}

bool FileSecretStore::saveAll(const QHash<QString, QString> &secrets, QString *errorOut) const {
    const QFileInfo fi(filePath_);
    const QString parentPath = fi.absolutePath();
    if (!QDir().mkpath(parentPath)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to create secret directory '%1'").arg(parentPath);
        }
        return false;
    }
    if (!QFile::setPermissions(parentPath, kOwnerOnlyDirPerms)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to restrict permissions on '%1'").arg(parentPath);
        }
        return false;
    }

    QJsonObject obj;
    for (auto it = secrets.constBegin(); it != secrets.constEnd(); ++it) {
        obj.insert(it.key(), it.value());
    }

    const QByteArray payload = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    QSaveFile out(filePath_);
    if (!out.open(QIODevice::WriteOnly)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to open secret store: %1").arg(out.errorString());
        }
        return false;
    }
    if (!out.setPermissions(kOwnerOnlyFilePerms)) {
        out.cancelWriting();
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to set owner-only permissions on secret store");
        }
        return false;
    }
    if (out.write(payload) != payload.size()) {
        out.cancelWriting();
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to write secret store: %1").arg(out.errorString());
        }
        return false;
    }
    if (!out.commit()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to commit secret store: %1").arg(out.errorString());
        }
        return false;
    }
    if (!QFile::setPermissions(filePath_, kOwnerOnlyFilePerms)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to enforce owner-only permissions on '%1'").arg(filePath_);
        }
        return false;
    }
    return true;
}

}
