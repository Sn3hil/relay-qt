#include "plugins/SyncplayClient.h"
#include "plugins/PluginBridge.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>

namespace relay::plugins {
namespace {

constexpr qsizetype kMaxReadBufferBytes = 1024 * 1024;
constexpr qint64 kRemoteApplySuppressMs = 900;
constexpr qint64 kMinPingReplyIntervalMs = 250;

}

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

bool SyncplayClient::isSyncSuppressed() const {
    return suppressTimer_.isValid() && suppressTimer_.elapsed() < kRemoteApplySuppressMs;
}

void SyncplayClient::attachPlayer(QObject *playerProxy) {
    if (playerProxy_ == playerProxy) return;
    if (playerProxy_) {
        disconnect(playerProxy_, nullptr, this, nullptr);
    }
    auto *proxy = qobject_cast<PluginPlayerProxy *>(playerProxy);
    playerProxy_ = proxy;
    if (!proxy) return;

    lastObservedPosition_ = proxy->position();

    connect(proxy, &PluginPlayerProxy::mediaLoaded, this, &SyncplayClient::announceCurrentFile);
    connect(proxy, &PluginPlayerProxy::pausedChanged, this, [this](bool) {
        if (!connected_ || isSyncSuppressed()) return;
        sendState(false, true);
    });
    connect(proxy, &PluginPlayerProxy::positionChanged, this, [this](double pos) {
        if (!connected_) {
            lastObservedPosition_ = pos;
            return;
        }
        const double jump = std::abs(pos - lastObservedPosition_);
        lastObservedPosition_ = pos;
        if (!isSyncSuppressed() && jump > 2.2) {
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
    port_ = (port > 0 && port <= 65535) ? port : 8999;
    useTls_ = useTls;
    username_ = username.trimmed().isEmpty() ? QStringLiteral("relay-user") : username.trimmed();
    room_ = room.trimmed().isEmpty() ? QStringLiteral("relay") : room.trimmed();
    password_ = password;

    if (host_.isEmpty()) {
        emit syncError(QStringLiteral("Syncplay host is empty"));
        return;
    }

    if (auto *proxy = qobject_cast<PluginPlayerProxy *>(playerProxy_)) {
        lastObservedPosition_ = proxy->position();
    }

    socket_ = std::make_unique<QSslSocket>();
    connect(socket_.get(), &QSslSocket::readyRead, this, [this]() {
        readBuffer_.append(socket_->readAll());
        if (readBuffer_.size() > kMaxReadBufferBytes) {
            sawSocketError_ = true;
            heartbeatTimer_.stop();
            socket_->abort();
            setStatus(false, false, QStringLiteral("Error: server response exceeded size limit"));
            emit syncError(QStringLiteral("Server response exceeded size limit"));
            return;
        }
        int nl = -1;
        while ((nl = readBuffer_.indexOf('\n')) >= 0) {
            const QByteArray line = readBuffer_.left(nl).trimmed();
            readBuffer_.remove(0, nl + 1);
            if (!line.isEmpty()) handleLine(line);
        }
    });

    connect(socket_.get(), &QSslSocket::disconnected, this, [this]() {
        heartbeatTimer_.stop();
        participants_.clear();
        emit participantsChanged();
        if (!sawSocketError_) {
            setStatus(false, false, QStringLiteral("Disconnected"));
        } else {
            connected_ = false;
            connecting_ = false;
            emit connectionChanged();
        }
    });

    connect(socket_.get(), &QAbstractSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        const QString err = socket_ ? socket_->errorString() : QStringLiteral("Socket error");
        sawSocketError_ = true;
        heartbeatTimer_.stop();
        setStatus(false, false, QStringLiteral("Error: %1").arg(err));
        emit syncError(err);
    });

    setStatus(false, true, QStringLiteral("Connecting to %1:%2...").arg(host_).arg(port_));
    if (useTls_) {
        // Syncplay servers negotiate TLS opportunistically via StartTLS over plain TCP.
        awaitingStartTls_ = true;
        connect(socket_.get(), &QSslSocket::connected, this, &SyncplayClient::sendStartTls);
        connect(socket_.get(), &QSslSocket::encrypted, this, &SyncplayClient::sendHello);
        socket_->connectToHost(host_, static_cast<quint16>(port_));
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
    awaitingStartTls_ = false;
    hasJoinedHello_ = false;
    sawSocketError_ = false;
    suppressTimer_.invalidate();
    lastPingReplyTimer_.invalidate();
    lastLatencyCalc_ = 0.0;
    lastRtt_ = 0.0;
    clientIgnoreSeq_ = 0;
    if (auto *proxy = qobject_cast<PluginPlayerProxy *>(playerProxy_)) {
        lastObservedPosition_ = proxy->position();
    } else {
        lastObservedPosition_ = 0.0;
    }
    if (!participants_.isEmpty()) {
        participants_.clear();
        emit participantsChanged();
    }
    if (!chatMessages_.isEmpty()) {
        chatMessages_.clear();
        emit chatMessagesChanged();
    }
    setStatus(false, false, QStringLiteral("Disconnected"));
}

void SyncplayClient::sendJsonLine(const QJsonObject &obj) {
    if (!socket_ || socket_->state() != QAbstractSocket::ConnectedState) return;
    QByteArray line = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    line.append("\r\n");
    socket_->write(line);
}

void SyncplayClient::sendStartTls() {
    sendJsonLine(QJsonObject{{QStringLiteral("TLS"), QJsonObject{{QStringLiteral("startTLS"), QStringLiteral("send")}}}});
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
    auto *proxy = qobject_cast<PluginPlayerProxy *>(playerProxy_);
    if (!proxy || !proxy->hasMedia()) return;
    const QString title = proxy->title();
    if (title.isEmpty()) return;
    QJsonObject setObj{
        {QStringLiteral("room"), QJsonObject{{QStringLiteral("name"), room_}}},
        {QStringLiteral("file"), QJsonObject{
            {QStringLiteral("name"), title},
            {QStringLiteral("duration"), proxy->duration()},
            {QStringLiteral("size"), 0},
        }},
    };
    sendJsonLine(QJsonObject{{QStringLiteral("Set"), setObj}});
}

void SyncplayClient::sendListRequest() {
    sendJsonLine(QJsonObject{{QStringLiteral("List"), QJsonValue::Null}});
}

void SyncplayClient::sendState(bool doSeek, bool includePlaystate, std::optional<int> serverIgnoreAck) {
    QJsonObject stateObj;
    const double nowSec = static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 1000.0;
    stateObj.insert(QStringLiteral("ping"), QJsonObject{
        {QStringLiteral("clientLatencyCalculation"), nowSec},
        {QStringLiteral("clientRtt"), lastRtt_},
        {QStringLiteral("latencyCalculation"), lastLatencyCalc_},
    });

    auto *proxy = qobject_cast<PluginPlayerProxy *>(playerProxy_);
    if (includePlaystate && proxy) {
        stateObj.insert(QStringLiteral("playstate"), QJsonObject{
            {QStringLiteral("position"), proxy->position()},
            {QStringLiteral("paused"), proxy->isPaused()},
            {QStringLiteral("doSeek"), doSeek},
        });
    }

    QJsonObject ignoreObj;
    if (doSeek && includePlaystate && proxy) {
        ignoreObj.insert(QStringLiteral("client"), ++clientIgnoreSeq_);
    }
    if (serverIgnoreAck.has_value()) {
        ignoreObj.insert(QStringLiteral("server"), *serverIgnoreAck);
    }
    if (!ignoreObj.isEmpty()) {
        stateObj.insert(QStringLiteral("ignoringOnTheFly"), ignoreObj);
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

    if (awaitingStartTls_ && root.contains(QStringLiteral("TLS"))) {
        awaitingStartTls_ = false;
        const QString status = root.value(QStringLiteral("TLS")).toObject().value(QStringLiteral("startTLS")).toString();
        if (status == QLatin1String("true") && socket_) {
            socket_->startClientEncryption();
            return;
        }
        sawSocketError_ = true;
        const QString msg = QStringLiteral("Server does not support StartTLS");
        if (socket_) socket_->abort();
        setStatus(false, false, QStringLiteral("Error: %1").arg(msg));
        emit syncError(msg);
        return;
    }

    if (root.contains(QStringLiteral("Hello"))) {
        const QJsonObject hello = root.value(QStringLiteral("Hello")).toObject();
        const QString assignedName = hello.value(QStringLiteral("username")).toString();
        if (!assignedName.isEmpty()) username_ = assignedName;
        const QString assignedRoom = hello.value(QStringLiteral("room")).toObject().value(QStringLiteral("name")).toString();
        if (!assignedRoom.isEmpty()) room_ = assignedRoom;
        if (auto *proxy = qobject_cast<PluginPlayerProxy *>(playerProxy_)) {
            lastObservedPosition_ = proxy->position();
        }
        setStatus(true, false, QStringLiteral("Connected (%1)").arg(room_));
        if (!hasJoinedHello_) {
            hasJoinedHello_ = true;
            appendChat(QStringLiteral("System"), QStringLiteral("Joined room '%1' as %2").arg(room_, username_), true);
        }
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
        if (!msg.isEmpty()) {
            sawSocketError_ = true;
            heartbeatTimer_.stop();
            setStatus(false, false, QStringLiteral("Error: %1").arg(msg));
            emit syncError(msg);
        }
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

    std::optional<int> serverIgnoreAck;
    const QJsonObject ignoreObj = stateObj.value(QStringLiteral("ignoringOnTheFly")).toObject();
    if (ignoreObj.contains(QStringLiteral("server"))) {
        serverIgnoreAck = ignoreObj.value(QStringLiteral("server")).toInt();
    }
    if (ignoreObj.contains(QStringLiteral("client"))) {
        const int ackedClient = ignoreObj.value(QStringLiteral("client")).toInt();
        if (ackedClient < clientIgnoreSeq_) {
            // Stale server state predates our latest local seek; acknowledge server seq only.
            if (serverIgnoreAck.has_value()) {
                sendState(false, false, serverIgnoreAck);
            }
            return;
        }
    }

    const QJsonObject playstate = stateObj.value(QStringLiteral("playstate")).toObject();
    auto *proxy = qobject_cast<PluginPlayerProxy *>(playerProxy_);
    if (!playstate.isEmpty() && proxy) {
        const QString setBy = playstate.value(QStringLiteral("setBy")).toString();
        if (setBy.isEmpty() || setBy != username_) {
            const bool remotePaused = playstate.value(QStringLiteral("paused")).toBool();
            const double remotePos = playstate.value(QStringLiteral("position")).toDouble();
            const bool doSeek = playstate.value(QStringLiteral("doSeek")).toBool();

            const bool localPaused = proxy->isPaused();
            const double localPos = proxy->position();

            if (doSeek || std::abs(localPos - remotePos) > 1.5 || remotePaused != localPaused) {
                suppressTimer_.restart();
            }
            if (doSeek || std::abs(localPos - remotePos) > 1.5) {
                proxy->seek(remotePos);
                lastObservedPosition_ = remotePos;
            }
            if (remotePaused != localPaused) {
                if (remotePaused) proxy->pause();
                else proxy->play();
            }
        }
    }

    if (serverIgnoreAck.has_value()) {
        sendState(false, true, serverIgnoreAck);
        lastPingReplyTimer_.restart();
    } else if (hasLatencyPing &&
               (!lastPingReplyTimer_.isValid() || lastPingReplyTimer_.elapsed() >= kMinPingReplyIntervalMs)) {
        sendState(false, true);
        lastPingReplyTimer_.restart();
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

}
