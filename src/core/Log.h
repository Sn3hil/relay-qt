#pragma once

#include <QLoggingCategory>
#include <QString>

Q_DECLARE_LOGGING_CATEGORY(relayApi)
Q_DECLARE_LOGGING_CATEGORY(relayAuth)
Q_DECLARE_LOGGING_CATEGORY(relayConfig)
Q_DECLARE_LOGGING_CATEGORY(relayMpv)
Q_DECLARE_LOGGING_CATEGORY(relayPlugin)
Q_DECLARE_LOGGING_CATEGORY(relayIpc)
Q_DECLARE_LOGGING_CATEGORY(relayPlatform)

namespace relay::core {

void configureLogging(bool debugEnabled, const QString &logFilePath = QString());

}
