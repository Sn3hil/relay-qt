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

/// Configures Qt categorized logging filters and optional log-file mirroring.
void configureLogging(bool debugEnabled, const QString &logFilePath = QString());

} // namespace relay::core
