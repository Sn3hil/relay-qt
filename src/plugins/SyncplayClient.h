#pragma once

#include <QObject>
#include <QSslSocket>
#include <QString>
#include <QTimer>
#include <QVariantList>

#include <memory>

namespace relay::plugins {

/// In-app Syncplay TCP/TLS JSON protocol client driving embedded playback via PluginPlayerProxy.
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
    void sendHello();
    void sendFileInfo();
    void sendListRequest();
    void sendState(bool doSeek, bool includePlaystate = true);
    void handleLine(const QByteArray &line);
    void handleStateMessage(const QJsonObject &stateObj);
    void handleListMessage(const QJsonObject &listObj);
    void appendChat(const QString &sender, const QString &message, bool isSystem);
    void setStatus(bool connected, bool connecting, const QString &text);

    std::unique_ptr<QSslSocket> socket_;
    QByteArray readBuffer_;
    QObject *playerProxy_ = nullptr;
    QTimer heartbeatTimer_;

    QString host_;
    int port_ = 8999;
    bool useTls_ = false;
    QString username_;
    QString room_;
    QString password_;

    bool connected_ = false;
    bool connecting_ = false;
    QString statusText_ = QStringLiteral("Disconnected");

    bool suppressLocalSync_ = false;
    double lastObservedPosition_ = 0.0;
    double lastLatencyCalc_ = 0.0;
    double lastRtt_ = 0.0;
    int clientIgnoreSeq_ = 0;

    QVariantList participants_;
    QVariantList chatMessages_;
};

} // namespace relay::plugins
