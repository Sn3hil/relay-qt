#include "plugins/SyncplayClient.h"
#include "core/Log.h"
#include "plugins/PluginBridge.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace relay::plugins {
namespace {

constexpr qsizetype kMaxReadBufferBytes = 1024 * 1024;
constexpr qint64 kRemoteApplySuppressMs = 900;
constexpr qint64 kRemoteSeekMaxWaitMs = 3500;
constexpr qint64 kMinPingReplyIntervalMs = 250;
constexpr double kHardSeekThresholdSec = 2.2;
constexpr double kSpeedNudgeMinSec = 0.6;
constexpr double kSpeedNudgeStopSec = 0.25;
constexpr double kMaxRttCompensationSec = 1.0;

bool jsonTruthy(const QJsonValue &val) {
    if (val.isBool()) return val.toBool();
    if (val.isString()) return val.toString().compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
    return false;
}

}

SyncplayClient::SyncplayClient(QObject *parent)
    : QObject(parent) {
    heartbeatTimer_.setInterval(1000);
    connect(&heartbeatTimer_, &QTimer::timeout, this, [this]() {
        if (connected_) sendState(false, true);
    });

    connectTimeoutTimer_.setSingleShot(true);
    connect(&connectTimeoutTimer_, &QTimer::timeout, this, [this]() {
        if (!connecting_) return;
        const QString msg = stageTimeoutDescription();
        qCWarning(relayPlugin) << "Syncplay timeout:" << msg;
        failConnection(msg);
    });
}

SyncplayClient::~SyncplayClient() {
    disconnectFromServer();
}

SyncplayClient::ParsedEndpoint SyncplayClient::parseEndpoint(const QString &rawHost, int fallbackPort) {
    const int safeFallback = (fallbackPort > 0 && fallbackPort <= 65535) ? fallbackPort : 8999;
    QString trimmed = rawHost.trimmed();
    if (trimmed.isEmpty()) {
        return {QString(), safeFallback};
    }

    const int schemeIdx = trimmed.indexOf(QStringLiteral("://"));
    if (schemeIdx > 0) {
        trimmed = trimmed.mid(schemeIdx + 3);
    }
    const int slashIdx = trimmed.indexOf(QLatin1Char('/'));
    if (slashIdx >= 0) {
        trimmed = trimmed.left(slashIdx);
    }
    trimmed = trimmed.trimmed();

    if (trimmed.startsWith(QLatin1Char('['))) {
        const int closeIdx = trimmed.indexOf(QLatin1Char(']'));
        if (closeIdx > 1) {
            const QString host = trimmed.mid(1, closeIdx - 1).trimmed();
            const QString tail = trimmed.mid(closeIdx + 1).trimmed();
            if (tail.startsWith(QLatin1Char(':'))) {
                bool ok = false;
                const int parsedPort = tail.mid(1).toInt(&ok);
                if (ok && parsedPort > 0 && parsedPort <= 65535) {
                    return {host, parsedPort};
                }
            }
            return {host, safeFallback};
        }
    }

    const int firstColon = trimmed.indexOf(QLatin1Char(':'));
    const int lastColon = trimmed.lastIndexOf(QLatin1Char(':'));
    if (firstColon > 0 && firstColon == lastColon) {
        bool ok = false;
        const int parsedPort = trimmed.mid(lastColon + 1).toInt(&ok);
        if (ok && parsedPort > 0 && parsedPort <= 65535) {
            return {trimmed.left(lastColon).trimmed(), parsedPort};
        }
    }

    return {trimmed, safeFallback};
}

SyncplayClient::TlsMode SyncplayClient::parseTlsMode(const QString &rawMode) {
    const QString norm = rawMode.trimmed().toLower();
    if (norm == QLatin1String("required") || norm == QLatin1String("true")) {
        return TlsMode::Required;
    }
    if (norm == QLatin1String("off") || norm == QLatin1String("false") || norm == QLatin1String("none")) {
        return TlsMode::Off;
    }
    return TlsMode::Auto;
}

QString SyncplayClient::tlsModeToString(TlsMode mode) {
    switch (mode) {
    case TlsMode::Auto:     return QStringLiteral("auto");
    case TlsMode::Required: return QStringLiteral("required");
    case TlsMode::Off:      return QStringLiteral("off");
    }
    return QStringLiteral("auto");
}

void SyncplayClient::setConnectTimeoutMs(int timeoutMs) {
    connectTimeoutMs_ = std::max(50, timeoutMs);
}

bool SyncplayClient::isSyncSuppressed() const {
    return suppressTimer_.isValid() && suppressTimer_.elapsed() < kRemoteApplySuppressMs;
}

void SyncplayClient::restoreSpeedIfNudging() {
    if (!speedNudgingActive_) return;
    speedNudgingActive_ = false;
    if (auto *proxy = qobject_cast<PluginPlayerProxy *>(playerProxy_)) {
        if (std::abs(proxy->speed() - basePlaybackSpeed_) > 0.005) {
            proxy->setSpeed(basePlaybackSpeed_);
        }
    }
}

QString SyncplayClient::stageTimeoutDescription() const {
    switch (stage_) {
    case HandshakeStage::ConnectingTcp:
        return QStringLiteral("Timed out connecting to %1:%2").arg(host_).arg(port_);
    case HandshakeStage::NegotiatingStartTls:
        return QStringLiteral("Timed out waiting for StartTLS response from %1:%2").arg(host_).arg(port_);
    case HandshakeStage::TlsHandshake:
        return QStringLiteral("Timed out during TLS handshake with %1:%2").arg(host_).arg(port_);
    case HandshakeStage::WaitingHello:
        return QStringLiteral("Timed out waiting for Syncplay Hello from %1:%2").arg(host_).arg(port_);
    case HandshakeStage::Idle:
    case HandshakeStage::Connected:
        return QStringLiteral("Connection timed out");
    }
    return QStringLiteral("Connection timed out");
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

    connect(proxy, &PluginPlayerProxy::mediaLoaded, this, [this]() {
        remoteSeekInFlight_ = false;
        localSeekPending_ = false;
        remoteSeekTimer_.invalidate();
        restoreSpeedIfNudging();
        if (auto *p = qobject_cast<PluginPlayerProxy *>(playerProxy_)) {
            lastObservedPosition_ = p->position();
        }
        announceCurrentFile();
    });

    connect(proxy, &PluginPlayerProxy::pausedChanged, this, [this](bool paused) {
        auto *p = qobject_cast<PluginPlayerProxy *>(playerProxy_);
        if (!connected_ || !p || !p->hasMedia() || isSyncSuppressed()) return;
        if (paused) restoreSpeedIfNudging();
        sendState(false, true);
    });

    connect(proxy, &PluginPlayerProxy::seekStarted, this, [this]() {
        auto *p = qobject_cast<PluginPlayerProxy *>(playerProxy_);
        if (!connected_ || !p || !p->hasMedia() || isSyncSuppressed() || remoteSeekInFlight_) return;
        localSeekPending_ = true;
    });

    connect(proxy, &PluginPlayerProxy::playbackRestarted, this, [this]() {
        auto *p = qobject_cast<PluginPlayerProxy *>(playerProxy_);
        if (!connected_ || !p || !p->hasMedia()) return;
        if (remoteSeekInFlight_) {
            remoteSeekInFlight_ = false;
            remoteSeekTimer_.invalidate();
            lastObservedPosition_ = p->position();
            suppressTimer_.restart();
            return;
        }
        if (localSeekPending_) {
            localSeekPending_ = false;
            lastObservedPosition_ = p->position();
            sendState(true, true);
        }
    });

    connect(proxy, &PluginPlayerProxy::positionChanged, this, [this](double pos) {
        auto *p = qobject_cast<PluginPlayerProxy *>(playerProxy_);
        if (!connected_ || !p || !p->hasMedia()) {
            lastObservedPosition_ = pos;
            return;
        }
        if (remoteSeekInFlight_) {
            if (std::abs(pos - pendingRemoteSeekTarget_) <= 1.0 ||
                (remoteSeekTimer_.isValid() && remoteSeekTimer_.elapsed() >= kRemoteSeekMaxWaitMs)) {
                remoteSeekInFlight_ = false;
                remoteSeekTimer_.invalidate();
                suppressTimer_.restart();
            }
            lastObservedPosition_ = pos;
            return;
        }

        const double jump = std::abs(pos - lastObservedPosition_);
        lastObservedPosition_ = pos;
        if (isSyncSuppressed()) {
            localSeekPending_ = false;
            return;
        }
        if (localSeekPending_ && jump > 0.35) {
            localSeekPending_ = false;
            sendState(true, true);
            return;
        }
        if (!p->isBuffering() && jump > kHardSeekThresholdSec) {
            sendState(true, true);
        }
    });
}

void SyncplayClient::connectToServer(const QString &host,
                                     int port,
                                     const QString &tlsMode,
                                     bool allowSelfSigned,
                                     const QString &username,
                                     const QString &room,
                                     const QString &password) {
    disconnectFromServer();

    const ParsedEndpoint endpoint = parseEndpoint(host, port);
    host_ = endpoint.host;
    port_ = endpoint.port;
    tlsMode_ = parseTlsMode(tlsMode);
    allowSelfSigned_ = allowSelfSigned;
    username_ = username.trimmed().isEmpty() ? QStringLiteral("relay-user") : username.trimmed();
    room_ = room.trimmed().isEmpty() ? QStringLiteral("relay") : room.trimmed();
    password_ = password;

    if (host_.isEmpty()) {
        setStatus(false, false, QStringLiteral("Error: Syncplay host is empty"), true);
        emit syncError(QStringLiteral("Syncplay host is empty"));
        return;
    }

    if (auto *proxy = qobject_cast<PluginPlayerProxy *>(playerProxy_)) {
        lastObservedPosition_ = proxy->position();
    }

    qCDebug(relayPlugin) << "Syncplay connecting to" << host_ << ":" << port_
                           << "tlsMode=" << tlsModeToString(tlsMode_)
                           << "allowSelfSigned=" << allowSelfSigned_
                           << "room=" << room_;

    socket_ = std::make_unique<QSslSocket>();
    connect(socket_.get(), &QSslSocket::readyRead, this, [this]() {
        readBuffer_.append(socket_->readAll());
        if (readBuffer_.size() > kMaxReadBufferBytes) {
            failConnection(QStringLiteral("Server response exceeded size limit"));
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
        connectTimeoutTimer_.stop();
        heartbeatTimer_.stop();
        restoreSpeedIfNudging();
        stage_ = HandshakeStage::Idle;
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

    connect(socket_.get(), &QSslSocket::sslErrors, this, [this](const QList<QSslError> &errors) {
        QStringList reasons;
        reasons.reserve(errors.size());
        for (const QSslError &e : errors) {
            reasons.append(e.errorString());
        }
        lastSslErrorSummary_ = reasons.join(QStringLiteral("; "));
        if (allowSelfSigned_ && socket_) {
            qCWarning(relayPlugin) << "Syncplay ignoring TLS certificate errors:" << lastSslErrorSummary_;
            ignoredSslErrors_ = true;
            socket_->ignoreSslErrors(errors);
        } else {
            qCWarning(relayPlugin) << "Syncplay TLS verification failed:" << lastSslErrorSummary_;
        }
    });

    connect(socket_.get(), &QAbstractSocket::errorOccurred, this, [this](QAbstractSocket::SocketError sockErr) {
        QString err = socket_ ? socket_->errorString() : QStringLiteral("Socket error");
        if (sockErr == QAbstractSocket::SslHandshakeFailedError && !lastSslErrorSummary_.isEmpty()) {
            err = QStringLiteral("TLS verification failed: %1").arg(lastSslErrorSummary_);
        }
        qCWarning(relayPlugin) << "Syncplay socket error:" << sockErr << err;
        failConnection(err);
    });

    stage_ = HandshakeStage::ConnectingTcp;
    setStatus(false, true, QStringLiteral("Connecting to %1:%2...").arg(host_).arg(port_));
    connectTimeoutTimer_.start(connectTimeoutMs_);

    if (tlsMode_ == TlsMode::Off) {
        connect(socket_.get(), &QSslSocket::connected, this, [this]() {
            beginHelloHandshake(QStringLiteral("Authenticating (Hello)..."));
        });
    } else {
        awaitingStartTls_ = true;
        connect(socket_.get(), &QSslSocket::connected, this, &SyncplayClient::sendStartTls);
        connect(socket_.get(), &QSslSocket::encrypted, this, [this]() {
            beginHelloHandshake(QStringLiteral("Authenticating (Hello)..."));
        });
    }
    socket_->connectToHost(host_, static_cast<quint16>(port_));
}

void SyncplayClient::disconnectFromServer() {
    connectTimeoutTimer_.stop();
    heartbeatTimer_.stop();
    restoreSpeedIfNudging();
    if (socket_) {
        socket_->disconnect(this);
        socket_->abort();
        socket_.reset();
    }
    readBuffer_.clear();
    stage_ = HandshakeStage::Idle;
    awaitingStartTls_ = false;
    hasJoinedHello_ = false;
    sawSocketError_ = false;
    ignoredSslErrors_ = false;
    lastSslErrorSummary_.clear();
    remoteSeekInFlight_ = false;
    localSeekPending_ = false;
    pendingRemoteSeekTarget_ = 0.0;
    suppressTimer_.invalidate();
    remoteSeekTimer_.invalidate();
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

void SyncplayClient::failConnection(const QString &message) {
    connectTimeoutTimer_.stop();
    heartbeatTimer_.stop();
    restoreSpeedIfNudging();
    sawSocketError_ = true;
    awaitingStartTls_ = false;
    stage_ = HandshakeStage::Idle;
    if (socket_) {
        socket_->abort();
    }
    setStatus(false, false, QStringLiteral("Error: %1").arg(message), true);
    emit syncError(message);
}

void SyncplayClient::beginHelloHandshake(const QString &statusMessage) {
    stage_ = HandshakeStage::WaitingHello;
    setStatus(false, true, statusMessage);
    connectTimeoutTimer_.start(connectTimeoutMs_);
    sendHello();
}

void SyncplayClient::sendJsonLine(const QJsonObject &obj) {
    if (!socket_ || socket_->state() != QAbstractSocket::ConnectedState) return;
    QByteArray line = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    line.append("\r\n");
    socket_->write(line);
}

void SyncplayClient::sendStartTls() {
    stage_ = HandshakeStage::NegotiatingStartTls;
    setStatus(false, true, QStringLiteral("Negotiating TLS with %1:%2...").arg(host_).arg(port_));
    connectTimeoutTimer_.start(connectTimeoutMs_);
    qCDebug(relayPlugin) << "Syncplay sending StartTLS probe";
    sendJsonLine(QJsonObject{{QStringLiteral("TLS"), QJsonObject{{QStringLiteral("startTLS"), QStringLiteral("send")}}}});
}

void SyncplayClient::sendHello() {
    qCDebug(relayPlugin) << "Syncplay sending Hello for room" << room_ << "as" << username_;
    QJsonObject features{
        {QStringLiteral("sharedPlaylists"), false},
        {QStringLiteral("chat"), true},
        {QStringLiteral("featureList"), true},
        {QStringLiteral("readiness"), true},
        {QStringLiteral("managedRooms"), false},
    };
    QJsonObject hello{
        {QStringLiteral("username"), username_},
        {QStringLiteral("room"), QJsonObject{{QStringLiteral("name"), room_}}},
        {QStringLiteral("version"), QStringLiteral("1.7.0")},
        {QStringLiteral("realversion"), QStringLiteral("1.7.0")},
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

void SyncplayClient::setReady(bool ready, bool manual) {
    if (ready_ != ready) {
        ready_ = ready;
        emit readyChanged();
    }
    if (connected_) {
        sendReadyState(manual);
        sendListRequest();
    }
}

void SyncplayClient::toggleReady() {
    setReady(!ready_, true);
}

void SyncplayClient::sendFileInfo() {
    auto *proxy = qobject_cast<PluginPlayerProxy *>(playerProxy_);
    if (!proxy || !proxy->hasMedia()) return;
    const QString title = proxy->title();
    if (title.isEmpty()) return;
    QJsonObject setObj{
        {QStringLiteral("file"), QJsonObject{
            {QStringLiteral("name"), title},
            {QStringLiteral("duration"), proxy->duration()},
            {QStringLiteral("size"), 0},
        }},
    };
    sendJsonLine(QJsonObject{{QStringLiteral("Set"), setObj}});
}

void SyncplayClient::sendReadyState(bool manual) {
    QJsonObject setObj{
        {QStringLiteral("ready"), QJsonObject{
            {QStringLiteral("isReady"), ready_},
            {QStringLiteral("manuallyInitiated"), manual},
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
    if (includePlaystate && proxy && proxy->hasMedia()) {
        stateObj.insert(QStringLiteral("playstate"), QJsonObject{
            {QStringLiteral("position"), proxy->position()},
            {QStringLiteral("paused"), proxy->isPaused()},
            {QStringLiteral("doSeek"), doSeek},
        });
    }

    QJsonObject ignoreObj;
    if (doSeek && includePlaystate && proxy && proxy->hasMedia()) {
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
        const QJsonValue tlsVal = root.value(QStringLiteral("TLS")).toObject().value(QStringLiteral("startTLS"));
        qCDebug(relayPlugin) << "Syncplay StartTLS reply:" << tlsVal;
        if (jsonTruthy(tlsVal) && socket_) {
            stage_ = HandshakeStage::TlsHandshake;
            setStatus(false, true, QStringLiteral("Performing TLS handshake..."));
            connectTimeoutTimer_.start(connectTimeoutMs_);
            socket_->startClientEncryption();
            return;
        }
        if (tlsMode_ == TlsMode::Auto) {
            appendChat(QStringLiteral("System"),
                       QStringLiteral("Server does not support StartTLS; continuing unencrypted."),
                       true);
            beginHelloHandshake(QStringLiteral("Authenticating (unencrypted)..."));
            return;
        }
        failConnection(QStringLiteral("Server does not support StartTLS"));
        return;
    }

    if (root.contains(QStringLiteral("Hello"))) {
        connectTimeoutTimer_.stop();
        stage_ = HandshakeStage::Connected;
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
            if (ignoredSslErrors_) {
                appendChat(QStringLiteral("System"),
                           QStringLiteral("Warning: connected using an unverified TLS certificate."),
                           true);
            }
            const QString motd = hello.value(QStringLiteral("motd")).toString().trimmed();
            if (!motd.isEmpty()) {
                appendChat(QStringLiteral("Server"), motd, true);
            }
        }
        sendFileInfo();
        sendReadyState(false);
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
        handleSetMessage(root.value(QStringLiteral("Set")).toObject());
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
            qCWarning(relayPlugin) << "Syncplay server error:" << msg;
            failConnection(msg);
        }
    }
}

void SyncplayClient::handleSetMessage(const QJsonObject &setObj) {
    const QJsonObject userMap = setObj.value(QStringLiteral("user")).toObject();
    for (auto it = userMap.constBegin(); it != userMap.constEnd(); ++it) {
        const QString user = it.key();
        const QJsonObject uo = it.value().toObject();
        const QJsonObject evt = uo.value(QStringLiteral("event")).toObject();
        if (evt.contains(QStringLiteral("joined")) && evt.value(QStringLiteral("joined")).toBool()) {
            if (user != username_) {
                appendChat(QStringLiteral("System"), QStringLiteral("%1 joined the room").arg(user), true);
            }
        } else if (evt.contains(QStringLiteral("left")) && evt.value(QStringLiteral("left")).toBool()) {
            appendChat(QStringLiteral("System"), QStringLiteral("%1 left the room").arg(user), true);
        }
        const QJsonObject fileObj = uo.value(QStringLiteral("file")).toObject();
        const QString fileName = fileObj.value(QStringLiteral("name")).toString();
        if (!fileName.isEmpty() && user != username_) {
            appendChat(QStringLiteral("System"), QStringLiteral("%1 loaded %2").arg(user, fileName), true);
        }
    }
    sendListRequest();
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

            double targetPos = remotePos;
            if (!remotePaused && lastRtt_ > 0.0) {
                targetPos += std::clamp(lastRtt_ * 0.5, 0.0, kMaxRttCompensationSec);
            }

            const bool localPaused = proxy->isPaused();
            const double localPos = proxy->position();
            const double drift = targetPos - localPos;
            const double absDrift = std::abs(drift);

            if (doSeek || absDrift > kHardSeekThresholdSec) {
                restoreSpeedIfNudging();
                suppressTimer_.restart();
                remoteSeekInFlight_ = true;
                pendingRemoteSeekTarget_ = targetPos;
                remoteSeekTimer_.restart();
                proxy->seek(targetPos);
                lastObservedPosition_ = targetPos;
            } else if (proxy->hasMedia() && !remotePaused && !localPaused && !proxy->isBuffering() &&
                       absDrift >= kSpeedNudgeMinSec) {
                if (!speedNudgingActive_) {
                    basePlaybackSpeed_ = proxy->speed() > 0.1 ? proxy->speed() : 1.0;
                    speedNudgingActive_ = true;
                }
                const double factor = (drift > 0.0) ? 1.04 : 0.96;
                proxy->setSpeed(std::clamp(basePlaybackSpeed_ * factor, 0.25, 4.0));
            } else if (speedNudgingActive_ && absDrift <= kSpeedNudgeStopSec) {
                restoreSpeedIfNudging();
            }

            if (remotePaused != localPaused) {
                suppressTimer_.restart();
                if (remotePaused) {
                    restoreSpeedIfNudging();
                    proxy->pause();
                } else {
                    proxy->play();
                }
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
        const QJsonValue readyVal = uo.value(QStringLiteral("isReady"));
        const bool hasReady = readyVal.isBool();
        const bool userReady = hasReady ? readyVal.toBool() : true;
        if (it.key() == username_ && hasReady && userReady != ready_) {
            ready_ = userReady;
            emit readyChanged();
        }
        participants_.append(QVariantMap{
            {QStringLiteral("username"), it.key()},
            {QStringLiteral("filename"), fileName},
            {QStringLiteral("isSelf"), it.key() == username_},
            {QStringLiteral("hasReady"), hasReady},
            {QStringLiteral("isReady"), userReady},
        });
    }
    emit participantsChanged();
}

void SyncplayClient::appendChat(const QString &sender, const QString &message, bool isSystem) {
    if (message.isEmpty()) return;
    const QString timestamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm"));
    chatMessages_.append(QVariantMap{
        {QStringLiteral("sender"), sender},
        {QStringLiteral("message"), message},
        {QStringLiteral("timestamp"), timestamp},
        {QStringLiteral("isSystem"), isSystem},
    });
    if (chatMessages_.size() > 150) {
        chatMessages_.removeFirst();
    }
    emit chatMessagesChanged();
    emit chatMessageAdded(sender, message, timestamp, isSystem);
}

void SyncplayClient::setStatus(bool connected, bool connecting, const QString &text, bool isError) {
    connected_ = connected;
    connecting_ = connecting;
    hasError_ = isError;
    statusText_ = text;
    emit connectionChanged();
}

}
