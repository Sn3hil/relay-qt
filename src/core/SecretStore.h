#pragma once

#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QString>

#include <optional>

namespace relay::core {

class SecretStore {
public:
    virtual ~SecretStore() = default;

    virtual QString backendName() const = 0;

    virtual bool isPersistent() const = 0;

    virtual std::optional<QString> readSecret(const QString &key, QString *errorOut = nullptr) = 0;
    virtual bool writeSecret(const QString &key, const QString &value, QString *errorOut = nullptr) = 0;
    virtual bool deleteSecret(const QString &key, QString *errorOut = nullptr) = 0;
};

class MemorySecretStore final : public SecretStore {
public:
    QString backendName() const override { return QStringLiteral("memory"); }
    bool isPersistent() const override { return false; }

    std::optional<QString> readSecret(const QString &key, QString *errorOut = nullptr) override {
        if (errorOut) errorOut->clear();
        QMutexLocker locker(&mutex_);
        const auto it = secrets_.constFind(key);
        if (it == secrets_.constEnd()) return std::nullopt;
        return it.value();
    }

    bool writeSecret(const QString &key, const QString &value, QString *errorOut = nullptr) override {
        if (errorOut) errorOut->clear();
        QMutexLocker locker(&mutex_);
        secrets_.insert(key, value);
        return true;
    }

    bool deleteSecret(const QString &key, QString *errorOut = nullptr) override {
        if (errorOut) errorOut->clear();
        QMutexLocker locker(&mutex_);
        secrets_.remove(key);
        return true;
    }

private:
    QHash<QString, QString> secrets_;
    mutable QMutex mutex_;
};

/// User-private persistent SecretStore saved with owner-only (0600) permissions.
class FileSecretStore final : public SecretStore {
public:
    explicit FileSecretStore(QString filePath = defaultFilePath());

    static QString defaultFilePath();

    QString backendName() const override { return QStringLiteral("Private file (0600)"); }
    bool isPersistent() const override { return true; }

    std::optional<QString> readSecret(const QString &key, QString *errorOut = nullptr) override;
    bool writeSecret(const QString &key, const QString &value, QString *errorOut = nullptr) override;
    bool deleteSecret(const QString &key, QString *errorOut = nullptr) override;

private:
    bool loadAll(QHash<QString, QString> &out, QString *errorOut) const;
    bool saveAll(const QHash<QString, QString> &secrets, QString *errorOut) const;

    QString filePath_;
    mutable QMutex mutex_;
};

}
