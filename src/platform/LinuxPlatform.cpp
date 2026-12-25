#include "platform/PlatformIntegration.h"
#include "core/Log.h"

#ifdef RELAY_HAS_DBUS
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>
#endif

namespace relay::platform {
namespace {

#ifdef RELAY_HAS_DBUS

struct DbusSecret {
    QDBusObjectPath session;
    QByteArray parameters;
    QByteArray value;
    QString contentType;
};

using DbusSecretMap = QMap<QDBusObjectPath, DbusSecret>;
using StringMap = QMap<QString, QString>;

QDBusArgument &operator<<(QDBusArgument &arg, const DbusSecret &s) {
    arg.beginStructure();
    arg << s.session << s.parameters << s.value << s.contentType;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, DbusSecret &s) {
    arg.beginStructure();
    arg >> s.session >> s.parameters >> s.value >> s.contentType;
    arg.endStructure();
    return arg;
}

void registerSecretServiceTypes() {
    static const bool registered = []() {
        qDBusRegisterMetaType<DbusSecret>();
        qDBusRegisterMetaType<DbusSecretMap>();
        qDBusRegisterMetaType<StringMap>();
        return true;
    }();
    Q_UNUSED(registered);
}

constexpr auto kServiceName = "org.freedesktop.secrets";
constexpr auto kServicePath = "/org/freedesktop/secrets";
constexpr auto kServiceIface = "org.freedesktop.Secret.Service";
constexpr auto kSessionIface = "org.freedesktop.Secret.Session";
constexpr auto kCollectionPath = "/org/freedesktop/secrets/aliases/default";
constexpr auto kCollectionIface = "org.freedesktop.Secret.Collection";
constexpr auto kItemIface = "org.freedesktop.Secret.Item";
constexpr int kDbusTimeoutMs = 5000;

struct DbusSessionGuard {
    QDBusObjectPath path;
    ~DbusSessionGuard() {
        if (!path.path().isEmpty()) {
            QDBusInterface session(QString::fromLatin1(kServiceName),
                                   path.path(),
                                   QString::fromLatin1(kSessionIface),
                                   QDBusConnection::sessionBus());
            session.setTimeout(kDbusTimeoutMs);
            session.call(QStringLiteral("Close"));
        }
    }
};

class LinuxSecretServiceStore final : public relay::core::SecretStore {
public:
    LinuxSecretServiceStore() { registerSecretServiceTypes(); }

    QString backendName() const override { return QStringLiteral("Secret Service (D-Bus)"); }
    bool isPersistent() const override { return true; }

    std::optional<QString> readSecret(const QString &key, QString *errorOut) override {
        if (errorOut) errorOut->clear();
        DbusSessionGuard session{openPlainSession(errorOut)};
        if (session.path.path().isEmpty()) return std::nullopt;

        const QList<QDBusObjectPath> items = searchItems(key, errorOut);
        if (items.isEmpty()) return std::nullopt;

        QDBusInterface svc(QString::fromLatin1(kServiceName),
                           QString::fromLatin1(kServicePath),
                           QString::fromLatin1(kServiceIface),
                           QDBusConnection::sessionBus());
        svc.setTimeout(kDbusTimeoutMs);
        QDBusMessage reply = svc.call(QStringLiteral("GetSecrets"),
                                      QVariant::fromValue(items),
                                      QVariant::fromValue(session.path));
        if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().isEmpty()) {
            if (errorOut) *errorOut = reply.errorMessage();
            return std::nullopt;
        }

        const DbusSecretMap map = qdbus_cast<DbusSecretMap>(reply.arguments().constFirst());
        const auto it = map.constFind(items.constFirst());
        if (it == map.constEnd()) return std::nullopt;
        return QString::fromUtf8(it.value().value);
    }

    bool writeSecret(const QString &key, const QString &value, QString *errorOut) override {
        if (errorOut) errorOut->clear();
        DbusSessionGuard session{openPlainSession(errorOut)};
        if (session.path.path().isEmpty()) return false;

        QVariantMap props;
        props.insert(QStringLiteral("org.freedesktop.Secret.Item.Label"),
                     QStringLiteral("relay-qt:%1").arg(key));
        props.insert(QStringLiteral("org.freedesktop.Secret.Item.Attributes"),
                     QVariant::fromValue(attributesForKey(key)));

        DbusSecret secret;
        secret.session = session.path;
        secret.value = value.toUtf8();
        secret.contentType = QStringLiteral("text/plain");

        QDBusInterface collection(QString::fromLatin1(kServiceName),
                                  QString::fromLatin1(kCollectionPath),
                                  QString::fromLatin1(kCollectionIface),
                                  QDBusConnection::sessionBus());
        collection.setTimeout(kDbusTimeoutMs);
        const QDBusMessage reply = collection.call(QStringLiteral("CreateItem"),
                                                   props,
                                                   QVariant::fromValue(secret),
                                                   true);
        if (reply.type() == QDBusMessage::ErrorMessage) {
            if (errorOut) *errorOut = reply.errorMessage();
            return false;
        }
        if (reply.arguments().size() >= 2) {
            const QDBusObjectPath item = qdbus_cast<QDBusObjectPath>(reply.arguments().at(0));
            const QDBusObjectPath prompt = qdbus_cast<QDBusObjectPath>(reply.arguments().at(1));
            if (item.path().isEmpty() || item.path() == QLatin1String("/") ||
                (!prompt.path().isEmpty() && prompt.path() != QLatin1String("/"))) {
                if (errorOut) {
                    *errorOut = QStringLiteral("Default keyring collection is locked or requires a prompt.");
                }
                return false;
            }
        }
        return true;
    }

    bool deleteSecret(const QString &key, QString *errorOut) override {
        if (errorOut) errorOut->clear();
        const QList<QDBusObjectPath> items = searchItems(key, errorOut);
        if (errorOut && !errorOut->isEmpty()) {
            return false;
        }
        bool ok = true;
        for (const QDBusObjectPath &itemPath : items) {
            QDBusInterface item(QString::fromLatin1(kServiceName),
                                itemPath.path(),
                                QString::fromLatin1(kItemIface),
                                QDBusConnection::sessionBus());
            item.setTimeout(kDbusTimeoutMs);
            const QDBusMessage reply = item.call(QStringLiteral("Delete"));
            if (reply.type() == QDBusMessage::ErrorMessage) {
                if (errorOut) *errorOut = reply.errorMessage();
                ok = false;
            } else if (!reply.arguments().isEmpty()) {
                const QDBusObjectPath prompt = qdbus_cast<QDBusObjectPath>(reply.arguments().constFirst());
                if (!prompt.path().isEmpty() && prompt.path() != QLatin1String("/")) {
                    if (errorOut) *errorOut = QStringLiteral("Deleting keyring item requires an unlock prompt.");
                    ok = false;
                }
            }
        }
        return ok;
    }

private:
    static StringMap attributesForKey(const QString &key) {
        return {
            {QStringLiteral("application"), QStringLiteral("relay-qt")},
            {QStringLiteral("key"), key},
        };
    }

    static QDBusObjectPath openPlainSession(QString *errorOut) {
        QDBusInterface svc(QString::fromLatin1(kServiceName),
                           QString::fromLatin1(kServicePath),
                           QString::fromLatin1(kServiceIface),
                           QDBusConnection::sessionBus());
        svc.setTimeout(kDbusTimeoutMs);
        const QDBusMessage reply = svc.call(QStringLiteral("OpenSession"),
                                            QStringLiteral("plain"),
                                            QVariant::fromValue(QDBusVariant(QString())));
        if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().size() < 2) {
            if (errorOut) *errorOut = reply.errorMessage();
            return {};
        }
        return qdbus_cast<QDBusObjectPath>(reply.arguments().at(1));
    }

    static QList<QDBusObjectPath> searchItems(const QString &key, QString *errorOut) {
        QDBusInterface svc(QString::fromLatin1(kServiceName),
                           QString::fromLatin1(kServicePath),
                           QString::fromLatin1(kServiceIface),
                           QDBusConnection::sessionBus());
        svc.setTimeout(kDbusTimeoutMs);
        const QDBusMessage reply =
            svc.call(QStringLiteral("SearchItems"), QVariant::fromValue(attributesForKey(key)));
        if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().isEmpty()) {
            if (errorOut) *errorOut = reply.errorMessage();
            return {};
        }

        const QList<QDBusObjectPath> unlocked =
            qdbus_cast<QList<QDBusObjectPath>>(reply.arguments().constFirst());
        if (!unlocked.isEmpty()) return unlocked;

        if (reply.arguments().size() > 1) {
            const QList<QDBusObjectPath> locked =
                qdbus_cast<QList<QDBusObjectPath>>(reply.arguments().at(1));
            if (!locked.isEmpty()) {
                const QDBusMessage unlockReply =
                    svc.call(QStringLiteral("Unlock"), QVariant::fromValue(locked));
                if (unlockReply.type() == QDBusMessage::ErrorMessage) {
                    if (errorOut) *errorOut = unlockReply.errorMessage();
                    return {};
                }
                if (unlockReply.arguments().size() >= 2) {
                    const QDBusObjectPath prompt =
                        qdbus_cast<QDBusObjectPath>(unlockReply.arguments().at(1));
                    if (!prompt.path().isEmpty() && prompt.path() != QLatin1String("/")) {
                        if (errorOut) *errorOut = QStringLiteral("Keyring is locked and requires interactive unlock.");
                        return {};
                    }
                }
                if (!unlockReply.arguments().isEmpty()) {
                    return qdbus_cast<QList<QDBusObjectPath>>(unlockReply.arguments().constFirst());
                }
            }
        }
        return {};
    }
};

#endif

class LinuxPlatform final : public PlatformIntegration {
public:
    ~LinuxPlatform() override { setPlaybackIdleInhibited(false); }

    std::shared_ptr<relay::core::SecretStore> createSecretStore() override {
#ifdef RELAY_HAS_DBUS
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (bus.isConnected() && bus.interface() &&
            bus.interface()->isServiceRegistered(QString::fromLatin1(kServiceName))) {
            qCInfo(relayPlatform) << "Using freedesktop Secret Service keyring";
            return std::make_shared<LinuxSecretServiceStore>();
        }
        qCWarning(relayPlatform) << "org.freedesktop.secrets not available; falling back to memory store";
#endif
        return std::make_shared<relay::core::MemorySecretStore>();
    }

    void setPlaybackIdleInhibited(bool inhibited) override {
#ifdef RELAY_HAS_DBUS
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected()) return;

        QDBusInterface saver(QStringLiteral("org.freedesktop.ScreenSaver"),
                             QStringLiteral("/org/freedesktop/ScreenSaver"),
                             QStringLiteral("org.freedesktop.ScreenSaver"),
                             bus);
        if (!saver.isValid()) return;
        saver.setTimeout(kDbusTimeoutMs);

        if (inhibited && !hasCookie_) {
            const QDBusReply<quint32> reply =
                saver.call(QStringLiteral("Inhibit"), QStringLiteral("relay-qt"), QStringLiteral("Playing video"));
            if (reply.isValid()) {
                inhibitCookie_ = reply.value();
                hasCookie_ = true;
            }
        } else if (!inhibited && hasCookie_) {
            saver.call(QStringLiteral("UnInhibit"), inhibitCookie_);
            hasCookie_ = false;
            inhibitCookie_ = 0;
        }
#else
        Q_UNUSED(inhibited);
#endif
    }

private:
#ifdef RELAY_HAS_DBUS
    quint32 inhibitCookie_ = 0;
    bool hasCookie_ = false;
#endif
};

}

std::unique_ptr<PlatformIntegration> createPlatformIntegration() {
    return std::make_unique<LinuxPlatform>();
}

}
