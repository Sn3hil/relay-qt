#include "ipc/SingleInstance.h"
#include "core/Log.h"

#include <QAbstractSocket>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QLocalSocket>
#include <QStandardPaths>

namespace relay::ipc {

SingleInstance::SingleInstance(const QString &configScopePath, QObject *parent)
    : QObject(parent)
    , serverName_(computeServerName(configScopePath)) {}

SingleInstance::~SingleInstance() {
    if (server_) {
        server_->close();
    }
}

QString SingleInstance::computeServerName(const QString &configScopePath) {
    const QFileInfo fi(configScopePath);
    QString canonical = fi.canonicalFilePath();
    if (canonical.isEmpty()) {
        canonical = fi.absoluteFilePath();
    }
    const QByteArray hash =
        QCryptographicHash::hash(canonical.toUtf8(), QCryptographicHash::Sha256).toHex().left(16);
    const QString socketLeaf = QStringLiteral("relay-qt-%1.sock").arg(QString::fromLatin1(hash));

#ifdef Q_OS_UNIX
    QString runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtimeDir.isEmpty()) {
        runtimeDir = QDir::tempPath();
    }
    return QDir(runtimeDir).filePath(socketLeaf);
#else
    return socketLeaf;
#endif
}

bool SingleInstance::startServer() {
#ifdef Q_OS_UNIX
    auto lock = std::make_unique<QLockFile>(serverName_ + QStringLiteral(".lock"));
    lock->setStaleLockTime(0);
    if (!lock->tryLock(0)) {
        return false;
    }
    if (QFileInfo::exists(serverName_)) {
        QString pong;
        if (sendCommand(QStringLiteral("PING"), &pong, 1000) && pong == QLatin1String("PONG")) {
            return false;
        }
        QLocalServer::removeServer(serverName_);
    }
    lockFile_ = std::move(lock);
#endif

    server_ = std::make_unique<QLocalServer>();
    server_->setSocketOptions(QLocalServer::UserAccessOption);
    if (!server_->listen(serverName_)) {
        if (server_->serverError() == QAbstractSocket::AddressInUseError) {
            // Check if a live instance owns the socket before cleaning up a stale socket file.
            QString pong;
            if (sendCommand(QStringLiteral("PING"), &pong, 1000) && pong == QLatin1String("PONG")) {
                server_.reset();
#ifdef Q_OS_UNIX
                lockFile_.reset();
#endif
                return false;
            }
            QLocalServer::removeServer(serverName_);
            if (!server_->listen(serverName_)) {
                qCWarning(relayIpc) << "Failed to listen on IPC socket" << serverName_ << ":"
                                    << server_->errorString();
                server_.reset();
#ifdef Q_OS_UNIX
                lockFile_.reset();
#endif
                return false;
            }
        } else {
            qCWarning(relayIpc) << "Failed to listen on IPC socket" << serverName_ << ":"
                                << server_->errorString();
            server_.reset();
#ifdef Q_OS_UNIX
            lockFile_.reset();
#endif
            return false;
        }
    }

    connect(server_.get(), &QLocalServer::newConnection, this, [this]() {
        while (server_ && server_->hasPendingConnections()) {
            QLocalSocket *client = server_->nextPendingConnection();
            auto buffer = std::make_shared<QByteArray>();
            connect(client, &QLocalSocket::readyRead, this, [this, client, buffer]() {
                constexpr qsizetype kMaxCmdBytes = 4096;
                buffer->append(client->readAll());
                if (buffer->size() > kMaxCmdBytes) {
                    client->disconnectFromServer();
                    return;
                }
                const int nl = buffer->indexOf('\n');
                if (nl < 0) return;

                const QString cmd = QString::fromUtf8(buffer->left(nl)).trimmed();
                buffer->clear();
                client->disconnect(this);
                if (cmd == QLatin1String("PING")) {
                    client->write("PONG\n");
                } else {
                    client->write("OK\n");
                    if (!cmd.isEmpty()) {
                        emit commandReceived(cmd);
                    }
                }
                client->flush();
                client->disconnectFromServer();
            });
            connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
        }
    });
    return true;
}

bool SingleInstance::sendCommand(const QString &command, QString *replyOut, int timeoutMs) const {
    QLocalSocket sock;
    sock.connectToServer(serverName_);
    if (!sock.waitForConnected(timeoutMs)) {
        return false;
    }
    sock.write(command.toUtf8());
    sock.write("\n");
    sock.flush();

    QByteArray resp;
    while (!resp.contains('\n') && resp.size() < 4096) {
        if (!sock.waitForReadyRead(timeoutMs)) {
            if (resp.isEmpty()) return false;
            break;
        }
        resp.append(sock.readAll());
    }
    if (replyOut) {
        const int nl = resp.indexOf('\n');
        *replyOut = QString::fromUtf8(nl >= 0 ? resp.left(nl) : resp).trimmed();
    }
    sock.disconnectFromServer();
    return true;
}

}
