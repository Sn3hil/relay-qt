#pragma once

#include <QLocalServer>
#include <QObject>
#include <QString>

#include <memory>

namespace relay::ipc {

/// Cross-platform single-instance local socket IPC (pure QtCore + QtNetwork).
class SingleInstance final : public QObject {
    Q_OBJECT

public:
    explicit SingleInstance(const QString &configScopePath, QObject *parent = nullptr);
    ~SingleInstance() override;

    static QString computeServerName(const QString &configScopePath);

    /// Attempts to start listening as primary instance. Returns false if another instance owns the socket.
    bool startServer();

    /// Sends a command line / action payload (e.g. "PING", "RAISE", "PLAY <target>") to an existing instance.
    bool sendCommand(const QString &command, QString *replyOut = nullptr, int timeoutMs = 1000) const;

    QString serverName() const { return serverName_; }

signals:
    void commandReceived(const QString &command);

private:
    QString serverName_;
    std::unique_ptr<QLocalServer> server_;
};

} // namespace relay::ipc
