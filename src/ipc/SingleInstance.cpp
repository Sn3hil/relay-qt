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
    const QString canonical = QFileInfo(configScopePath).absoluteFilePath();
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
    server_ = std::make_unique<QLocalServer>();
    if (!server_->listen(serverName_)) {
        if (server_->serverError() == QAbstractSocket::AddressInUseError) {
            // Check if a live instance owns the socket before cleaning up a stale socket file.
            QString pong;
            if (sendCommand(QStringLiteral("PING"), &pong, 250) && pong == QLatin1String("PONG")) {
                server_.reset();
                return false;
            }
            QLocalServer::removeServer(serverName_);
            if (!server_->listen(serverName_)) {
                qCWarning(relayIpc) << "Failed to listen on IPC socket" << serverName_ << ":"
                                    << server_->errorString();
                server_.reset();
                return false;
            }
        } else {
            qCWarning(relayIpc) << "Failed to listen on IPC socket" << serverName_ << ":"
                                << server_->errorString();
            server_.reset();
            return false;
        }
    }

    connect(server_.get(), &QLocalServer::newConnection, this, [this]() {
        while (server_ && server_->hasPendingConnections()) {
            QLocalSocket *client = server_->nextPendingConnection();
            connect(client, &QLocalSocket::readyRead, this, [this, client]() {
                const QString cmd = QString::fromUtf8(client->readAll()).trimmed();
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
    if (!sock.waitForReadyRead(timeoutMs)) {
        return false;
    }
    if (replyOut) {
        *replyOut = QString::fromUtf8(sock.readAll()).trimmed();
    }
    sock.disconnectFromServer();
    return true;
}

} // namespace relay::ipc
