#pragma once

#include <QHash>
#include <QString>

#include <optional>

namespace relay::core {

/// Platform-agnostic interface for storing sensitive credentials (OAuth tokens, API keys).
class SecretStore {
public:
    virtual ~SecretStore() = default;

    /// Human-readable backend name (e.g. "macOS Keychain", "Secret Service", "memory").
    virtual QString backendName() const = 0;

    /// False when no OS keyring exists and credentials live only for the current session.
    virtual bool isPersistent() const = 0;

    virtual std::optional<QString> readSecret(const QString &key, QString *errorOut = nullptr) = 0;
    virtual bool writeSecret(const QString &key, const QString &value, QString *errorOut = nullptr) = 0;
    virtual bool deleteSecret(const QString &key, QString *errorOut = nullptr) = 0;
};

/// Ephemeral in-memory SecretStore used in tests and as fallback when no OS keyring is running.
class MemorySecretStore final : public SecretStore {
public:
    QString backendName() const override { return QStringLiteral("memory"); }
    bool isPersistent() const override { return false; }

    std::optional<QString> readSecret(const QString &key, QString *errorOut = nullptr) override {
        if (errorOut) errorOut->clear();
        const auto it = secrets_.constFind(key);
        if (it == secrets_.constEnd()) return std::nullopt;
        return it.value();
    }

    bool writeSecret(const QString &key, const QString &value, QString *errorOut = nullptr) override {
        if (errorOut) errorOut->clear();
        secrets_.insert(key, value);
        return true;
    }

    bool deleteSecret(const QString &key, QString *errorOut = nullptr) override {
        if (errorOut) errorOut->clear();
        secrets_.remove(key);
        return true;
    }

private:
    QHash<QString, QString> secrets_;
};

} // namespace relay::core
