#include "core/Log.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>

#include <cstdio>
#include <memory>

Q_LOGGING_CATEGORY(relayApi, "relay.api")
Q_LOGGING_CATEGORY(relayAuth, "relay.auth")
Q_LOGGING_CATEGORY(relayConfig, "relay.config")
Q_LOGGING_CATEGORY(relayMpv, "relay.mpv")
Q_LOGGING_CATEGORY(relayPlugin, "relay.plugin")
Q_LOGGING_CATEGORY(relayIpc, "relay.ipc")
Q_LOGGING_CATEGORY(relayPlatform, "relay.platform")

namespace relay::core {
namespace {

QMutex &logMutex() {
    static QMutex m;
    return m;
}

std::unique_ptr<QFile> &logFileSlot() {
    static std::unique_ptr<QFile> f;
    return f;
}

bool g_debugMirrorToStderr = false;

const char *msgTypeLabel(QtMsgType type) {
    switch (type) {
    case QtDebugMsg:    return "DEBUG";
    case QtInfoMsg:     return "INFO";
    case QtWarningMsg:  return "WARN";
    case QtCriticalMsg: return "CRIT";
    case QtFatalMsg:    return "FATAL";
    }
    return "LOG";
}

void relayMessageHandler(QtMsgType type, const QMessageLogContext &ctx, const QString &msg) {
    const QString ts = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    const QString cat = ctx.category ? QString::fromUtf8(ctx.category) : QStringLiteral("default");
    const QString line = QStringLiteral("[%1] [%2] [%3] %4\n")
                             .arg(ts, QString::fromLatin1(msgTypeLabel(type)), cat, msg);

    QMutexLocker locker(&logMutex());
    if (auto &file = logFileSlot(); file && file->isOpen()) {
        file->write(line.toUtf8());
        file->flush();
    }
    if (g_debugMirrorToStderr || type >= QtWarningMsg) {
        const QByteArray utf8 = line.toUtf8();
        std::fwrite(utf8.constData(), 1, static_cast<size_t>(utf8.size()), stderr);
    }
}

}

void configureLogging(bool debugEnabled, const QString &logFilePath) {
    if (debugEnabled) {
        QLoggingCategory::setFilterRules(QStringLiteral(
            "relay.*.debug=true\n"
            "qt.qpa.wayland.textinput.debug=false"));
    } else {
        QLoggingCategory::setFilterRules(QStringLiteral(
            "relay.*.debug=false\n"
            "qt.qpa.wayland*=false\n"
            "qt.text.*=false"));
    }

    QMutexLocker locker(&logMutex());
    g_debugMirrorToStderr = debugEnabled;

    auto &slot = logFileSlot();
    if (slot) {
        slot->close();
        slot.reset();
    }

    if (!logFilePath.isEmpty()) {
        const QFileInfo fi(logFilePath);
        QDir().mkpath(fi.absolutePath());
        auto file = std::make_unique<QFile>(logFilePath);
        if (file->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            file->setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            slot = std::move(file);
        } else {
            const QByteArray err = QStringLiteral("Failed to open log file '%1': %2\n")
                                       .arg(logFilePath, file->errorString())
                                       .toUtf8();
            std::fwrite(err.constData(), 1, static_cast<size_t>(err.size()), stderr);
        }
    }

    if (!logFilePath.isEmpty() || debugEnabled) {
        qInstallMessageHandler(relayMessageHandler);
    } else {
        qInstallMessageHandler(nullptr);
    }
}

}
