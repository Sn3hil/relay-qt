#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSslError>
#include <QSslSocket>
#include <QString>
#include <QTimer>
#include <QVariantList>

#include <memory>
#include <optional>

namespace relay::plugins {

class SyncplayClient : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool connected READ isConnected NOTIFY connectionChanged)
    Q_PROPERTY(bool connecting READ isConnecting NOTIFY connectionChanged)
    Q_PROPERTY(bool hasError READ hasError NOTIFY connectionChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY connectionChanged)
    Q_PROPERTY(QString host READ host NOTIFY connectionChanged)
    Q_PROPERTY(int port READ port NOTIFY connectionChanged)
    Q_PROPERTY(QString tlsMode READ tlsModeString NOTIFY connectionChanged)
    Q_PROPERTY(QString room READ room NOTIFY connectionChanged)
    Q_PROPERTY(QString username READ username NOTIFY connectionChanged)
    Q_PROPERTY(bool ready READ isReady NOTIFY readyChanged)
    Q_PROPERTY(QVariantList participants READ participants NOTIFY participantsChanged)
    Q_PROPERTY(QVariantList chatMessages READ chatMessages NOTIFY chatMessagesChanged)

public:
    enum class TlsMode {
        Auto,
        Required,
        Off
    };
    Q_ENUM(TlsMode)

    struct ParsedEndpoint {
        QString host;
        int port = 8999;
    };

    explicit SyncplayClient(QObject *parent = nullptr);
    ~SyncplayClient() override;

    static ParsedEndpoint parseEndpoint(const QString &rawHost, int fallbackPort);
    static TlsMode parseTlsMode(const QString &rawMode);
    static QString tlsModeToString(TlsMode mode);

    void setConnectTimeoutMs(int timeoutMs);

    Q_INVOKABLE void attachPlayer(QObject *playerProxy);
    Q_INVOKABLE void connectToServer(const QString &host,
                                     int port,
                                     const QString &tlsMode,
                                     bool allowSelfSigned,
                                     const QString &username,
                                     const QString &room,
                                     const QString &password = QString());
    Q_INVOKABLE void disconnectFromServer();
    Q_INVOKABLE void sendChat(const QString &message);
    Q_INVOKABLE void announceCurrentFile();
    Q_INVOKABLE void setReady(bool ready, bool manual = true);
    Q_INVOKABLE void toggleReady();

    bool isConnected() const { return connected_; }
    bool isConnecting() const { return connecting_; }
    bool hasError() const { return hasError_; }
    QString statusText() const { return statusText_; }
    QString host() const { return host_; }
    int port() const { return port_; }
    QString tlsModeString() const { return tlsModeToString(tlsMode_); }
    QString room() const { return room_; }
    QString username() const { return username_; }
    bool isReady() const { return ready_; }
    QVariantList participants() const { return participants_; }
    QVariantList chatMessages() const { return chatMessages_; }

signals:
    void connectionChanged();
    void readyChanged();
    void participantsChanged();
    void chatMessagesChanged();
    void chatMessageAdded(const QString &sender,
                          const QString &message,
                          const QString &timestamp,
                          bool isSystem);
    void syncError(const QString &message);

private:
    enum class HandshakeStage {
        Idle,
        ConnectingTcp,
        NegotiatingStartTls,
        TlsHandshake,
        WaitingHello,
        Connected
    };

    void sendJsonLine(const QJsonObject &obj);
    void sendStartTls();
    void sendHello();
    void sendFileInfo();
    void sendReadyState(bool manual);
    void sendListRequest();
    void sendState(bool doSeek, bool includePlaystate = true, std::optional<int> serverIgnoreAck = std::nullopt);
    void handleLine(const QByteArray &line);
    void handleSetMessage(const QJsonObject &setObj);
    void handleStateMessage(const QJsonObject &stateObj);
    void handleListMessage(const QJsonObject &listObj);
    void appendChat(const QString &sender, const QString &message, bool isSystem);
    void setStatus(bool connected, bool connecting, const QString &text, bool isError = false);
    void failConnection(const QString &message);
    void beginHelloHandshake(const QString &statusMessage);
    bool isSyncSuppressed() const;
    void restoreSpeedIfNudging();
    QString stageTimeoutDescription() const;

    std::unique_ptr<QSslSocket> socket_;
    QByteArray readBuffer_;
    QPointer<QObject> playerProxy_;
    QTimer heartbeatTimer_;
    QTimer connectTimeoutTimer_;
    int connectTimeoutMs_ = 10000;

    QString host_;
    int port_ = 8999;
    TlsMode tlsMode_ = TlsMode::Auto;
    bool allowSelfSigned_ = false;
    HandshakeStage stage_ = HandshakeStage::Idle;
    bool awaitingStartTls_ = false;
    bool hasJoinedHello_ = false;
    bool sawSocketError_ = false;
    bool ignoredSslErrors_ = false;
    QString lastSslErrorSummary_;
    QString username_;
    QString room_;
    QString password_;

    bool connected_ = false;
    bool connecting_ = false;
    bool hasError_ = false;
    bool ready_ = true;
    QString statusText_ = QStringLiteral("Disconnected");

    QElapsedTimer suppressTimer_;
    QElapsedTimer remoteSeekTimer_;
    QElapsedTimer lastPingReplyTimer_;
    bool remoteSeekInFlight_ = false;
    bool localSeekPending_ = false;
    double pendingRemoteSeekTarget_ = 0.0;
    double lastObservedPosition_ = 0.0;
    double lastLatencyCalc_ = 0.0;
    double lastRtt_ = 0.0;
    int clientIgnoreSeq_ = 0;

    bool speedNudgingActive_ = false;
    double basePlaybackSpeed_ = 1.0;

    QVariantList participants_;
    QVariantList chatMessages_;
};

}
