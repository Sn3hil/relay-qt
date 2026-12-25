#pragma once

#include <QLocalServer>
#include <QObject>
#include <QString>

#include <memory>

namespace relay::ipc {

class SingleInstance final : public QObject {
    Q_OBJECT

public:
    explicit SingleInstance(const QString &configScopePath, QObject *parent = nullptr);
    ~SingleInstance() override;

    static QString computeServerName(const QString &configScopePath);

    bool startServer();

    bool sendCommand(const QString &command, QString *replyOut = nullptr, int timeoutMs = 1000) const;

    QString serverName() const { return serverName_; }

signals:
    void commandReceived(const QString &command);

private:
    QString serverName_;
    std::unique_ptr<QLocalServer> server_;
};

}
