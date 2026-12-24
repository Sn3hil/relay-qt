#include "core/Log.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QTextStream>

#include <cstdio>

Q_LOGGING_CATEGORY(relayApi, "relay.api")
Q_LOGGING_CATEGORY(relayAuth, "relay.auth")
Q_LOGGING_CATEGORY(relayConfig, "relay.config")
Q_LOGGING_CATEGORY(relayMpv, "relay.mpv")
Q_LOGGING_CATEGORY(relayPlugin, "relay.plugin")
Q_LOGGING_CATEGORY(relayIpc, "relay.ipc")
Q_LOGGING_CATEGORY(relayPlatform, "relay.platform")

namespace relay::core {
namespace {

QMutex g_logMutex;
QFile *g_logFile = nullptr;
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

    QMutexLocker locker(&g_logMutex);
    if (g_logFile && g_logFile->isOpen()) {
        g_logFile->write(line.toUtf8());
        g_logFile->flush();
    }
    if (g_debugMirrorToStderr || type >= QtWarningMsg) {
        const QByteArray utf8 = line.toUtf8();
        std::fwrite(utf8.constData(), 1, static_cast<size_t>(utf8.size()), stderr);
    }
}

} // namespace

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

    QMutexLocker locker(&g_logMutex);
    g_debugMirrorToStderr = debugEnabled;

    if (g_logFile) {
        g_logFile->close();
        delete g_logFile;
        g_logFile = nullptr;
    }

    if (!logFilePath.isEmpty()) {
        const QFileInfo fi(logFilePath);
        QDir().mkpath(fi.absolutePath());
        auto *file = new QFile(logFilePath);
        if (file->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            g_logFile = file;
        } else {
            delete file;
        }
    }

    if (!logFilePath.isEmpty() || debugEnabled) {
        qInstallMessageHandler(relayMessageHandler);
    } else {
        qInstallMessageHandler(nullptr);
    }
}

} // namespace relay::core
