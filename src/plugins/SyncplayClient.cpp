#include "plugins/SyncplayClient.h"
#include "core/Log.h"
#include "plugins/PluginBridge.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>

#include <cmath>

namespace relay::plugins {

SyncplayClient::SyncplayClient(QObject *parent)
    : QObject(parent) {
    heartbeatTimer_.setInterval(1000);
    connect(&heartbeatTimer_, &QTimer::timeout, this, [this]() {
        if (connected_) sendState(false, true);
    });
}

SyncplayClient::~SyncplayClient() {
    disconnectFromServer();
}

void SyncplayClient::attachPlayer(QObject *playerProxy) {
    if (playerProxy_ == playerProxy) return;
    if (playerProxy_) {
        disconnect(playerProxy_, nullptr, this, nullptr);
    }
    playerProxy_ = playerProxy;
    auto *proxy = qobject_cast<PluginPlayerProxy *>(playerProxy_);
    if (!proxy) return;

    connect(proxy, &PluginPlayerProxy::mediaLoaded, this, &SyncplayClient::announceCurrentFile);
    connect(proxy, &PluginPlayerProxy::pausedChanged, this, [this](bool) {
        if (!connected_ || suppressLocalSync_) return;
        sendState(false, true);
    });
    connect(proxy, &PluginPlayerProxy::positionChanged, this, [this](double pos) {
        if (!connected_) {
            lastObservedPosition_ = pos;
            return;
        }
        const double jump = std::abs(pos - lastObservedPosition_);
        lastObservedPosition_ = pos;
        if (!suppressLocalSync_ && jump > 2.2) {
            sendState(true, true);
        }
    });
}

void SyncplayClient::connectToServer(const QString &host,
                                     int port,
                                     bool useTls,
                                     const QString &username,
                                     const QString &room,
                                     const QString &password) {
    disconnectFromServer();

    host_ = host.trimmed();
    port_ = port > 0 ? port : 8999;
    useTls_ = useTls;
    username_ = username.trimmed().isEmpty() ? QStringLiteral("relay-user") : username.trimmed();
    room_ = room.trimmed().isEmpty() ? QStringLiteral("relay") : room.trimmed();
    password_ = password;

    if (host_.isEmpty()) {
        emit syncError(QStringLiteral("Syncplay host is empty"));
        return;
    }

    socket_ = std::make_unique<QSslSocket>();
    connect(socket_.get(), &QSslSocket::readyRead, this, [this]() {
        readBuffer_.append(socket_->readAll());
        int nl = -1;
        while ((nl = readBuffer_.indexOf('\n')) >= 0) {
            const QByteArray line = readBuffer_.left(nl).trimmed();
            readBuffer_.remove(0, nl + 1);
            if (!line.isEmpty()) handleLine(line);
        }
    });

    connect(socket_.get(), &QSslSocket::disconnected, this, [this]() {
        heartbeatTimer_.stop();
        setStatus(false, false, QStringLiteral("Disconnected"));
    });

    connect(socket_.get(), &QAbstractSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        const QString err = socket_ ? socket_->errorString() : QStringLiteral("Socket error");
        heartbeatTimer_.stop();
        setStatus(false, false, QStringLiteral("Error: %1").arg(err));
        emit syncError(err);
    });

    setStatus(false, true, QStringLiteral("Connecting to %1:%2...").arg(host_).arg(port_));
    if (useTls_) {
        connect(socket_.get(), &QSslSocket::encrypted, this, &SyncplayClient::sendHello);
        socket_->connectToHostEncrypted(host_, static_cast<quint16>(port_));
    } else {
        connect(socket_.get(), &QSslSocket::connected, this, &SyncplayClient::sendHello);
        socket_->connectToHost(host_, static_cast<quint16>(port_));
    }
}

void SyncplayClient::disconnectFromServer() {
    heartbeatTimer_.stop();
    if (socket_) {
        socket_->disconnect(this);
        socket_->abort();
        socket_.reset();
    }
    readBuffer_.clear();
    participants_.clear();
    emit participantsChanged();
    setStatus(false, false, QStringLiteral("Disconnected"));
}

void SyncplayClient::sendJsonLine(const QJsonObject &obj) {
    if (!socket_ || socket_->state() != QAbstractSocket::ConnectedState) return;
    QByteArray line = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    line.append("\r\n");
    socket_->write(line);
}

void SyncplayClient::sendHello() {
    QJsonObject features{
        {QStringLiteral("sharedPlaylists"), false},
        {QStringLiteral("chat"), true},
        {QStringLiteral("featureList"), true},
        {QStringLiteral("readiness"), false},
        {QStringLiteral("managedRooms"), false},
    };
    QJsonObject hello{
        {QStringLiteral("username"), username_},
        {QStringLiteral("room"), QJsonObject{{QStringLiteral("name"), room_}}},
        {QStringLiteral("version"), QStringLiteral("1.7.0")},
        {QStringLiteral("features"), features},
    };
    if (!password_.isEmpty()) {
        const QByteArray md5 =
            QCryptographicHash::hash(password_.toUtf8(), QCryptographicHash::Md5).toHex();
        hello.insert(QStringLiteral("password"), QString::fromLatin1(md5));
    }
    sendJsonLine(QJsonObject{{QStringLiteral("Hello"), hello}});
}

void SyncplayClient::announceCurrentFile() {
    if (connected_) sendFileInfo();
}

void SyncplayClient::sendFileInfo() {
    QString title = QStringLiteral("Relay Stream");
    double duration = 0.0;
    if (playerProxy_) {
        const QString t = playerProxy_->property("title").toString();
        if (!t.isEmpty()) title = t;
        duration = playerProxy_->property("duration").toDouble();
    }
    QJsonObject setObj{
        {QStringLiteral("room"), QJsonObject{{QStringLiteral("name"), room_}}},
        {QStringLiteral("file"), QJsonObject{
            {QStringLiteral("name"), title},
            {QStringLiteral("duration"), duration},
            {QStringLiteral("size"), 0},
        }},
    };
    sendJsonLine(QJsonObject{{QStringLiteral("Set"), setObj}});
}

void SyncplayClient::sendListRequest() {
    sendJsonLine(QJsonObject{{QStringLiteral("List"), QJsonValue::Null}});
}

void SyncplayClient::sendState(bool doSeek, bool includePlaystate) {
    QJsonObject stateObj;
    const double nowSec = static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 1000.0;
    stateObj.insert(QStringLiteral("ping"), QJsonObject{
        {QStringLiteral("clientLatencyCalculation"), nowSec},
        {QStringLiteral("clientRtt"), lastRtt_},
        {QStringLiteral("latencyCalculation"), lastLatencyCalc_},
    });

    if (includePlaystate && playerProxy_) {
        const double pos = playerProxy_->property("position").toDouble();
        const bool paused = playerProxy_->property("paused").toBool();
        stateObj.insert(QStringLiteral("playstate"), QJsonObject{
            {QStringLiteral("position"), pos},
            {QStringLiteral("paused"), paused},
            {QStringLiteral("doSeek"), doSeek},
        });
        if (doSeek) {
            stateObj.insert(QStringLiteral("ignoringOnTheFly"),
                            QJsonObject{{QStringLiteral("client"), ++clientIgnoreSeq_}});
        }
    }

    sendJsonLine(QJsonObject{{QStringLiteral("State"), stateObj}});
}

void SyncplayClient::sendChat(const QString &message) {
    const QString trimmed = message.trimmed();
    if (!connected_ || trimmed.isEmpty()) return;
    sendJsonLine(QJsonObject{{QStringLiteral("Chat"), trimmed}});
}

void SyncplayClient::handleLine(const QByteArray &line) {
    const QJsonDocument doc = QJsonDocument::fromJson(line);
    if (!doc.isObject()) return;
    const QJsonObject root = doc.object();

    if (root.contains(QStringLiteral("Hello"))) {
        const QJsonObject hello = root.value(QStringLiteral("Hello")).toObject();
        const QString assignedName = hello.value(QStringLiteral("username")).toString();
        if (!assignedName.isEmpty()) username_ = assignedName;
        setStatus(true, false, QStringLiteral("Connected (%1)").arg(room_));
        appendChat(QStringLiteral("System"), QStringLiteral("Joined room '%1' as %2").arg(room_, username_), true);
        sendFileInfo();
        sendListRequest();
        heartbeatTimer_.start();
        return;
    }

    if (root.contains(QStringLiteral("State"))) {
        handleStateMessage(root.value(QStringLiteral("State")).toObject());
    }
    if (root.contains(QStringLiteral("List"))) {
        handleListMessage(root.value(QStringLiteral("List")).toObject());
    }
    if (root.contains(QStringLiteral("Set"))) {
        sendListRequest();
    }
    if (root.contains(QStringLiteral("Chat"))) {
        const QJsonValue chatVal = root.value(QStringLiteral("Chat"));
        if (chatVal.isObject()) {
            const QJsonObject co = chatVal.toObject();
            appendChat(co.value(QStringLiteral("username")).toString(),
                       co.value(QStringLiteral("message")).toString(),
                       false);
        }
    }
    if (root.contains(QStringLiteral("Error"))) {
        const QString msg = root.value(QStringLiteral("Error")).toObject().value(QStringLiteral("message")).toString();
        if (!msg.isEmpty()) emit syncError(msg);
    }
}

void SyncplayClient::handleStateMessage(const QJsonObject &stateObj) {
    const QJsonObject ping = stateObj.value(QStringLiteral("ping")).toObject();
    const bool hasLatencyPing = ping.contains(QStringLiteral("latencyCalculation"));
    if (hasLatencyPing) {
        lastLatencyCalc_ = ping.value(QStringLiteral("latencyCalculation")).toDouble();
    }
    if (ping.contains(QStringLiteral("serverRtt"))) {
        lastRtt_ = ping.value(QStringLiteral("serverRtt")).toDouble();
    }

    const QJsonObject playstate = stateObj.value(QStringLiteral("playstate")).toObject();
    auto *proxy = qobject_cast<PluginPlayerProxy *>(playerProxy_);
    if (!playstate.isEmpty() && proxy) {
        const QString setBy = playstate.value(QStringLiteral("setBy")).toString();
        if (!setBy.isEmpty() && setBy != username_) {
            const bool remotePaused = playstate.value(QStringLiteral("paused")).toBool();
            const double remotePos = playstate.value(QStringLiteral("position")).toDouble();
            const bool doSeek = playstate.value(QStringLiteral("doSeek")).toBool();

            const bool localPaused = proxy->isPaused();
            const double localPos = proxy->position();

            suppressLocalSync_ = true;
            if (doSeek || std::abs(localPos - remotePos) > 1.5) {
                proxy->seek(remotePos);
                lastObservedPosition_ = remotePos;
            }
            if (remotePaused != localPaused) {
                if (remotePaused) proxy->pause();
                else proxy->play();
            }
            suppressLocalSync_ = false;
        }
    }

    if (hasLatencyPing) {
        sendState(false, true);
    }
}

void SyncplayClient::handleListMessage(const QJsonObject &listObj) {
    participants_.clear();
    const QJsonObject roomUsers = listObj.value(room_).toObject();
    for (auto it = roomUsers.constBegin(); it != roomUsers.constEnd(); ++it) {
        const QJsonObject uo = it.value().toObject();
        const QString fileName = uo.value(QStringLiteral("file")).toObject().value(QStringLiteral("name")).toString();
        participants_.append(QVariantMap{
            {QStringLiteral("username"), it.key()},
            {QStringLiteral("filename"), fileName},
            {QStringLiteral("isSelf"), it.key() == username_},
        });
    }
    emit participantsChanged();
}

void SyncplayClient::appendChat(const QString &sender, const QString &message, bool isSystem) {
    if (message.isEmpty()) return;
    chatMessages_.append(QVariantMap{
        {QStringLiteral("sender"), sender},
        {QStringLiteral("message"), message},
        {QStringLiteral("timestamp"), QDateTime::currentDateTime().toString(QStringLiteral("HH:mm"))},
        {QStringLiteral("isSystem"), isSystem},
    });
    if (chatMessages_.size() > 150) {
        chatMessages_.removeFirst();
    }
    emit chatMessagesChanged();
}

void SyncplayClient::setStatus(bool connected, bool connecting, const QString &text) {
    connected_ = connected;
    connecting_ = connecting;
    statusText_ = text;
    emit connectionChanged();
}

} // namespace relay::plugins
