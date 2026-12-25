#pragma once

#include <QLocalServer>
#include <QLockFile>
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

signals:
    void commandReceived(const QString &command);

private:
    QString serverName_;
#ifdef Q_OS_UNIX
    std::unique_ptr<QLockFile> lockFile_;
#endif
    std::unique_ptr<QLocalServer> server_;
};

}
