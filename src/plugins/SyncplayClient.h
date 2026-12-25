#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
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
    Q_PROPERTY(QString statusText READ statusText NOTIFY connectionChanged)
    Q_PROPERTY(QString room READ room NOTIFY connectionChanged)
    Q_PROPERTY(QString username READ username NOTIFY connectionChanged)
    Q_PROPERTY(QVariantList participants READ participants NOTIFY participantsChanged)
    Q_PROPERTY(QVariantList chatMessages READ chatMessages NOTIFY chatMessagesChanged)

public:
    explicit SyncplayClient(QObject *parent = nullptr);
    ~SyncplayClient() override;

    Q_INVOKABLE void attachPlayer(QObject *playerProxy);
    Q_INVOKABLE void connectToServer(const QString &host,
                                     int port,
                                     bool useTls,
                                     const QString &username,
                                     const QString &room,
                                     const QString &password = QString());
    Q_INVOKABLE void disconnectFromServer();
    Q_INVOKABLE void sendChat(const QString &message);
    Q_INVOKABLE void announceCurrentFile();

    bool isConnected() const { return connected_; }
    bool isConnecting() const { return connecting_; }
    QString statusText() const { return statusText_; }
    QString room() const { return room_; }
    QString username() const { return username_; }
    QVariantList participants() const { return participants_; }
    QVariantList chatMessages() const { return chatMessages_; }

signals:
    void connectionChanged();
    void participantsChanged();
    void chatMessagesChanged();
    void syncError(const QString &message);

private:
    void sendJsonLine(const QJsonObject &obj);
    void sendStartTls();
    void sendHello();
    void sendFileInfo();
    void sendListRequest();
    void sendState(bool doSeek, bool includePlaystate = true, std::optional<int> serverIgnoreAck = std::nullopt);
    void handleLine(const QByteArray &line);
    void handleStateMessage(const QJsonObject &stateObj);
    void handleListMessage(const QJsonObject &listObj);
    void appendChat(const QString &sender, const QString &message, bool isSystem);
    void setStatus(bool connected, bool connecting, const QString &text);
    bool isSyncSuppressed() const;

    std::unique_ptr<QSslSocket> socket_;
    QByteArray readBuffer_;
    QPointer<QObject> playerProxy_;
    QTimer heartbeatTimer_;

    QString host_;
    int port_ = 8999;
    bool useTls_ = false;
    bool awaitingStartTls_ = false;
    bool hasJoinedHello_ = false;
    bool sawSocketError_ = false;
    QString username_;
    QString room_;
    QString password_;

    bool connected_ = false;
    bool connecting_ = false;
    QString statusText_ = QStringLiteral("Disconnected");

    QElapsedTimer suppressTimer_;
    QElapsedTimer lastPingReplyTimer_;
    double lastObservedPosition_ = 0.0;
    double lastLatencyCalc_ = 0.0;
    double lastRtt_ = 0.0;
    int clientIgnoreSeq_ = 0;

    QVariantList participants_;
    QVariantList chatMessages_;
};

}
