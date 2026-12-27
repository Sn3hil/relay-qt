#include "plugins/PluginManager.h"
#include "plugins/SyncplayClient.h"
#include "core/KeybindUtils.h"
#include "core/Log.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QKeyCombination>
#include <QKeySequence>
#include <QStandardPaths>
#include <QUrl>

namespace relay::plugins {

PluginManager::PluginManager(relay::core::Config *config,
                             std::shared_ptr<relay::core::SecretStore> secrets,
                             relay::core::PlaybackCoordinator *playback,
                             relay::player::MpvController *mpv,
                             relay::ui::AppController *app,
                             ThemeManager *themeManager,
                             QNetworkAccessManager *nam,
                             QObject *parent)
    : QObject(parent)
    , config_(config)
    , secrets_(std::move(secrets))
    , playback_(playback)
    , mpv_(mpv)
    , app_(app)
    , themeManager_(themeManager)
    , nam_(nam)
    , builtInPluginsDir_(defaultBuiltInPluginsDir())
    , userPluginsDir_(defaultUserPluginsDir())
    , pluginDataRoot_(defaultPluginDataRoot()) {
    if (!nam_) {
        nam_ = new QNetworkAccessManager(this);
    }
    if (config_) {
        connect(config_, &relay::core::Config::playerKeybindsChanged,
                this, &PluginManager::rebuildKeybindState);
    }
    reloadPlugins();
}

PluginManager::~PluginManager() {
    stopAllSidecars();
}

QString PluginManager::defaultBuiltInPluginsDir() {
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        QDir(appDir).filePath(QStringLiteral("plugins")),
        QDir(appDir).filePath(QStringLiteral("../Resources/plugins")),
        QDir(appDir).filePath(QStringLiteral("../share/relay-qt/plugins")),
#ifdef RELAY_BUILTIN_PLUGINS_DIR
        QStringLiteral(RELAY_BUILTIN_PLUGINS_DIR),
#endif
    };
    for (const QString &c : candidates) {
        if (QFileInfo::exists(c)) return QFileInfo(c).absoluteFilePath();
    }
    return candidates.first();
}

QString PluginManager::defaultUserPluginsDir() {
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(appData).filePath(QStringLiteral("plugins"));
}

QString PluginManager::defaultPluginDataRoot() {
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(appData).filePath(QStringLiteral("plugin-data"));
}

void PluginManager::setDirectories(const QString &builtInDir,
                                   const QString &userDir,
                                   const QString &dataRoot) {
    builtInPluginsDir_ = builtInDir;
    userPluginsDir_ = userDir;
    pluginDataRoot_ = dataRoot;
    reloadPlugins();
}

void PluginManager::scanDirectory(const QString &dirPath,
                                  bool isBuiltin,
                                  QHash<QString, PluginManifest> &byId) {
    const QDir parentDir(dirPath);
    if (!parentDir.exists()) return;

    const QStringList entries = parentDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &folder : entries) {
        const QString fullPath = parentDir.filePath(folder);
        if (!QFileInfo::exists(QDir(fullPath).filePath(QStringLiteral("manifest.json")))) {
            continue;
        }
        PluginManifest manifest;
        QString err;
        if (!parsePluginManifest(fullPath, isBuiltin, &manifest, &err)) {
            baseDiscoveryWarnings_.append(err);
            qCWarning(relayPlugin) << err;
            continue;
        }
        if (byId.contains(manifest.id)) {
            const PluginManifest &existing = byId.value(manifest.id);
            const QString warn = existing.isBuiltin
                ? QStringLiteral("Ignored plugin '%1' in %2: cannot override built-in plugin ID").arg(manifest.id, fullPath)
                : QStringLiteral("Ignored duplicate plugin '%1' in %2").arg(manifest.id, fullPath);
            baseDiscoveryWarnings_.append(warn);
            qCWarning(relayPlugin) << warn;
            continue;
        }
        byId.insert(manifest.id, std::move(manifest));
    }
}

void PluginManager::reloadPlugins() {
    stopAllSidecars();
    baseDiscoveryWarnings_.clear();
    sidecarWarnings_.clear();
    discoveryWarnings_.clear();
    QHash<QString, PluginManifest> byId;
    scanDirectory(builtInPluginsDir_, true, byId);
    scanDirectory(userPluginsDir_, false, byId);

    for (PluginBridge *b : std::as_const(bridges_)) {
        b->deleteLater();
    }
    bridges_.clear();

    manifests_ = byId.values();
    std::sort(manifests_.begin(), manifests_.end(), [](const PluginManifest &a, const PluginManifest &b) {
        if (a.isBuiltin != b.isBuiltin) return a.isBuiltin > b.isBuiltin;
        return a.name.toLower() < b.name.toLower();
    });

    QList<PluginManifest> themePlugins;
    for (const PluginManifest &m : std::as_const(manifests_)) {
        if (m.type == QLatin1String("theme")) {
            themePlugins.append(m);
        }
    }
    if (themeManager_) {
        themeManager_->setThemePlugins(themePlugins);
    }

    rebuildPluginState();
    emit pluginsChanged();
}

void PluginManager::rebuildPluginState() {
    pluginsModel_.clear();
    activeSidebars_.clear();
    activeOsdOverlays_.clear();
    activeEntryPlugins_.clear();

    for (const PluginManifest &m : std::as_const(manifests_)) {
        const bool enabled = isPluginEnabled(m.id);

        if (m.type != QLatin1String("theme")) {
            QString settingsQmlUrl;
            if (!m.settingsQmlRelPath.isEmpty()) {
                const QString abs = resolveContainedPath(m.rootDir, m.settingsQmlRelPath);
                if (!abs.isEmpty() && QFileInfo(abs).isFile()) {
                    settingsQmlUrl = QUrl::fromLocalFile(abs).toString();
                }
            }

            QStringList perms = m.permissions.values();
            std::sort(perms.begin(), perms.end());

            pluginsModel_.append(QVariantMap{
                {QStringLiteral("id"), m.id},
                {QStringLiteral("name"), m.name},
                {QStringLiteral("version"), m.version},
                {QStringLiteral("type"), m.type},
                {QStringLiteral("author"), m.author},
                {QStringLiteral("description"), m.description},
                {QStringLiteral("isBuiltin"), m.isBuiltin},
                {QStringLiteral("enabled"), enabled},
                {QStringLiteral("permissions"), perms},
                {QStringLiteral("settingsSchema"), m.settingsSchema},
                {QStringLiteral("settingsQmlUrl"), settingsQmlUrl},
                {QStringLiteral("hasSettings"), !m.settingsSchema.isEmpty() || !settingsQmlUrl.isEmpty()},
            });
        }

        if (!enabled || m.type == QLatin1String("theme")) {
            if (!enabled && m.id == QLatin1String("relay.builtin.syncplay")) {
                if (auto *bridge = bridges_.value(m.id, nullptr)) {
                    if (auto *sp = qobject_cast<SyncplayClient *>(bridge->syncplay())) {
                        sp->disconnectFromServer();
                    }
                }
            }
            continue;
        }

        if (m.playerSidebar.present && m.permissions.contains(QStringLiteral("ui.playerSidebar"))) {
            const QString abs = resolveContainedPath(m.rootDir, m.playerSidebar.qmlRelPath);
            if (!abs.isEmpty() && QFileInfo(abs).isFile()) {
                activeSidebars_.append(QVariantMap{
                    {QStringLiteral("pluginId"), m.id},
                    {QStringLiteral("title"), m.playerSidebar.title},
                    {QStringLiteral("qmlUrl"), QUrl::fromLocalFile(abs).toString()},
                    {QStringLiteral("width"), m.playerSidebar.width},
                });
            }
        }

        if (m.osdOverlay.present && m.permissions.contains(QStringLiteral("ui.osd"))) {
            const QString abs = resolveContainedPath(m.rootDir, m.osdOverlay.qmlRelPath);
            if (!abs.isEmpty() && QFileInfo(abs).isFile()) {
                activeOsdOverlays_.append(QVariantMap{
                    {QStringLiteral("pluginId"), m.id},
                    {QStringLiteral("qmlUrl"), QUrl::fromLocalFile(abs).toString()},
                    {QStringLiteral("slot"), m.osdOverlay.slot},
                });
            }
        }

        if (!m.entryQmlRelPath.isEmpty()) {
            const QString abs = resolveContainedPath(m.rootDir, m.entryQmlRelPath);
            if (!abs.isEmpty() && QFileInfo(abs).isFile()) {
                activeEntryPlugins_.append(QVariantMap{
                    {QStringLiteral("pluginId"), m.id},
                    {QStringLiteral("qmlUrl"), QUrl::fromLocalFile(abs).toString()},
                });
            }
        }
    }

    syncSidecarProcesses();
    discoveryWarnings_ = baseDiscoveryWarnings_ + sidecarWarnings_;
    rebuildKeybindState();
    emit activePluginsChanged();
}

void PluginManager::stopSidecarProcess(QProcess *proc) {
    if (!proc) return;
    proc->disconnect();
    if (proc->state() != QProcess::NotRunning) {
        proc->terminate();
        if (!proc->waitForFinished(1000)) {
            proc->kill();
        }
    }
    proc->deleteLater();
}

void PluginManager::stopAllSidecars() {
    for (QProcess *proc : std::as_const(sidecarProcesses_)) {
        stopSidecarProcess(proc);
    }
    sidecarProcesses_.clear();
}

void PluginManager::syncSidecarProcesses() {
    sidecarWarnings_.clear();
    QSet<QString> desired;
    for (const PluginManifest &m : std::as_const(manifests_)) {
        if (m.type != QLatin1String("sidecar") || !isPluginEnabled(m.id)) continue;
        if (!m.permissions.contains(QStringLiteral("process")) || m.sidecarCommand.isEmpty()) {
            continue;
        }
        desired.insert(m.id);
        if (sidecarProcesses_.contains(m.id)) continue;

        QString program;
        if (m.sidecarCommand.contains(QLatin1Char('/'))) {
            program = resolveContainedPath(m.rootDir, m.sidecarCommand);
        } else {
            program = QStandardPaths::findExecutable(m.sidecarCommand);
        }
        if (program.isEmpty()) {
            sidecarWarnings_.append(
                QStringLiteral("Sidecar '%1' executable not found: %2").arg(m.id, m.sidecarCommand));
            continue;
        }

        auto *proc = new QProcess(this);
        proc->setWorkingDirectory(m.rootDir);
        proc->setProcessChannelMode(QProcess::ForwardedErrorChannel);
        const QString pluginId = m.id;
        connect(proc, &QProcess::readyReadStandardOutput, this, [this, proc, pluginId]() {
            while (proc->canReadLine()) {
                const QByteArray line = proc->readLine().trimmed();
                if (line.isEmpty()) continue;
                const QJsonDocument doc = QJsonDocument::fromJson(line);
                if (doc.isObject()) {
                    emit sidecarMessageReceived(pluginId, doc.object());
                }
            }
        });
        connect(proc, &QProcess::finished, this, [this, proc, pluginId](int, QProcess::ExitStatus) {
            if (sidecarProcesses_.value(pluginId) == proc) {
                sidecarProcesses_.remove(pluginId);
            }
            proc->deleteLater();
        });
        proc->start(program, m.sidecarArgs);
        if (proc->waitForStarted(1500)) {
            sidecarProcesses_.insert(m.id, proc);
        } else {
            sidecarWarnings_.append(
                QStringLiteral("Sidecar '%1' failed to start: %2").arg(m.id, proc->errorString()));
            proc->deleteLater();
        }
    }

    const QStringList runningIds = sidecarProcesses_.keys();
    for (const QString &id : runningIds) {
        if (!desired.contains(id)) {
            stopSidecarProcess(sidecarProcesses_.take(id));
        }
    }
}

bool PluginManager::sendSidecarMessage(const QString &pluginId, const QJsonObject &message) {
    QProcess *proc = sidecarProcesses_.value(pluginId, nullptr);
    if (!proc || proc->state() != QProcess::Running) return false;
    QByteArray line = QJsonDocument(message).toJson(QJsonDocument::Compact);
    line.append('\n');
    return proc->write(line) == line.size();
}

bool PluginManager::isSidecarRunning(const QString &pluginId) const {
    QProcess *proc = sidecarProcesses_.value(pluginId, nullptr);
    return proc && proc->state() == QProcess::Running;
}

bool PluginManager::isPluginEnabled(const QString &pluginId) const {
    for (const auto &m : manifests_) {
        if (m.id == pluginId) {
            return config_ ? config_->isPluginEnabled(pluginId, m.defaultEnabled) : m.defaultEnabled;
        }
    }
    return false;
}

void PluginManager::setPluginEnabled(const QString &pluginId, bool enabled) {
    if (config_) {
        config_->setPluginEnabled(pluginId, enabled);
    }
    rebuildPluginState();
    emit pluginsChanged();
}

QObject *PluginManager::bridgeForPlugin(const QString &pluginId) {
    if (auto *existing = bridges_.value(pluginId, nullptr)) {
        return existing;
    }

    for (const PluginManifest &m : std::as_const(manifests_)) {
        if (m.id == pluginId) {
            const QString dataDir = resolveContainedPath(pluginDataRoot_, m.id);
            if (dataDir.isEmpty()) {
                qCWarning(relayPlugin) << "Refusing unsafe plugin data directory for id" << m.id;
                return nullptr;
            }
            auto *bridge = new PluginBridge(m, dataDir, config_, secrets_, playback_, mpv_, app_, nam_, this);
            connect(bridge->ui(), &PluginUiProxy::sidebarVisibilityRequested,
                    this, &PluginManager::sidebarVisibilityRequested);
            connect(bridge->settings(), &PluginSettingsProxy::changed,
                    this, [this](const QString &, const QVariant &) {
                        rebuildKeybindState();
                    });
            bridges_.insert(pluginId, bridge);
            return bridge;
        }
    }
    return nullptr;
}

bool PluginManager::canTriggerAction(const PluginManifest &manifest,
                                     const PluginActionDef &act,
                                     bool isAutoRepeat) const {
    if (manifest.id == QLatin1String("relay.builtin.syncplay") &&
        act.id == QLatin1String("open_quick_chat")) {
        if (isAutoRepeat) return false;

        auto *bridge = bridges_.value(manifest.id, nullptr);
        if (!bridge) return false;
        auto *sp = qobject_cast<SyncplayClient *>(bridge->syncplay());
        if (!sp || !sp->isConnected()) return false;

        const QVariant overlayVar = bridge->settings()->get(QStringLiteral("chatOverlayEnabled"));
        const bool overlayEnabled = (!overlayVar.isValid() || overlayVar.isNull())
            ? true
            : overlayVar.toBool();
        if (!overlayEnabled) return false;
    }
    return true;
}

bool PluginManager::dispatchKeyEvent(int qtKey, int qtModifiers) {
    return dispatchPlayerKeyEvent(qtKey, qtModifiers, QString(), false);
}

bool PluginManager::dispatchPlayerKeyEvent(int qtKey,
                                           int qtModifiers,
                                           const QString &text,
                                           bool isAutoRepeat) {
    if (qtKey == Qt::Key_Control || qtKey == Qt::Key_Shift || qtKey == Qt::Key_Alt ||
        qtKey == Qt::Key_Meta || qtKey == Qt::Key_Super_L || qtKey == Qt::Key_Super_R ||
        qtKey == 0) {
        return false;
    }
    const QString pressedCanonical =
        relay::core::KeybindUtils::qtEventToCanonical(qtKey, qtModifiers, text);
    const Qt::KeyboardModifiers mods(qtModifiers & ~Qt::KeypadModifier);
    const QKeySequence pressed(QKeyCombination(mods, static_cast<Qt::Key>(qtKey)));
    if (pressedCanonical.isEmpty() && pressed.isEmpty()) return false;

    for (const PluginManifest &m : std::as_const(manifests_)) {
        if (!isPluginEnabled(m.id) || m.actions.isEmpty()) continue;

        auto *bridge = qobject_cast<PluginBridge *>(bridgeForPlugin(m.id));
        if (!bridge) continue;

        const QJsonObject savedObj = config_ ? config_->pluginSettings(m.id) : QJsonObject();

        for (const PluginActionDef &act : m.actions) {
            QString keybindStr = act.defaultKeybind;
            if (!act.settingKey.isEmpty()) {
                if (savedObj.contains(act.settingKey)) {
                    keybindStr = savedObj.value(act.settingKey).toString().trimmed();
                } else {
                    const QString configured = bridge->settings()->get(act.settingKey).toString().trimmed();
                    if (!configured.isEmpty()) keybindStr = configured;
                }
            }
            if (keybindStr.isEmpty()) continue;

            const QString expectedCanonical = relay::core::KeybindUtils::normalizeQtKey(keybindStr);
            const QKeySequence expected = QKeySequence::fromString(keybindStr, QKeySequence::PortableText);
            const bool matched = (!pressedCanonical.isEmpty() && pressedCanonical == expectedCanonical) ||
                                 (!expected.isEmpty() && expected == pressed);
            if (matched && canTriggerAction(m, act, isAutoRepeat)) {
                bridge->actions()->emitAction(act.id);
                return true;
            }
        }
    }
    return false;
}

QString PluginManager::matchingPlayerAction(int qtKey, int qtModifiers, const QString &text) const {
    if (!config_) return {};
    const QString pressedCanonical =
        relay::core::KeybindUtils::qtEventToCanonical(qtKey, qtModifiers, text);
    if (pressedCanonical.isEmpty()) return {};

    for (const auto &def : relay::core::KeybindUtils::defaultPlayerShortcuts()) {
        const QString bound = config_->playerKeybind(def.id);
        if (!bound.isEmpty() && bound == pressedCanonical) {
            return def.id;
        }
    }
    return {};
}

QList<relay::core::PluginKeybindInput> PluginManager::collectPluginKeybindInputs() const {
    QList<relay::core::PluginKeybindInput> out;
    for (const PluginManifest &m : std::as_const(manifests_)) {
        if (!isPluginEnabled(m.id) || m.type == QLatin1String("theme")) continue;

        const QJsonObject savedObj = config_ ? config_->pluginSettings(m.id) : QJsonObject();
        QSet<QString> coveredSettingKeys;

        for (const PluginActionDef &act : m.actions) {
            QString keyStr = act.defaultKeybind;
            if (!act.settingKey.isEmpty()) {
                coveredSettingKeys.insert(act.settingKey);
                if (savedObj.contains(act.settingKey)) {
                    keyStr = savedObj.value(act.settingKey).toString().trimmed();
                } else {
                    for (const QVariant &sv : m.settingsSchema) {
                        const QVariantMap field = sv.toMap();
                        if (field.value(QStringLiteral("key")).toString() == act.settingKey) {
                            const QString def = field.value(QStringLiteral("default")).toString().trimmed();
                            if (!def.isEmpty()) keyStr = def;
                            break;
                        }
                    }
                }
            }
            if (keyStr.isEmpty()) continue;
            out.append(relay::core::PluginKeybindInput{
                m.id,
                m.name,
                act.id,
                act.label.isEmpty() ? act.id : act.label,
                keyStr,
            });
        }

        for (const QVariant &sv : m.settingsSchema) {
            const QVariantMap field = sv.toMap();
            if (field.value(QStringLiteral("type")).toString() != QLatin1String("keybind")) continue;
            const QString k = field.value(QStringLiteral("key")).toString();
            if (k.isEmpty() || coveredSettingKeys.contains(k)) continue;
            const QString keyStr = savedObj.contains(k)
                ? savedObj.value(k).toString().trimmed()
                : field.value(QStringLiteral("default")).toString().trimmed();
            if (keyStr.isEmpty()) continue;
            const QString lbl = field.value(QStringLiteral("label")).toString().trimmed();
            out.append(relay::core::PluginKeybindInput{
                m.id,
                m.name,
                k,
                lbl.isEmpty() ? k : lbl,
                keyStr,
            });
        }
    }
    return out;
}

void PluginManager::rebuildKeybindState() {
    const QList<relay::core::PluginKeybindInput> pluginInputs = collectPluginKeybindInputs();

    cachedKeybindings_ =
        relay::core::KeybindConflictDetector::collectBindings(config_, pluginInputs);
    const QList<relay::core::KeybindConflict> conflicts =
        relay::core::KeybindConflictDetector::detectConflicts(cachedKeybindings_);

    keybindConflicts_ = relay::core::KeybindConflictDetector::conflictsToVariantList(conflicts);
    allKeybindings_ = relay::core::KeybindConflictDetector::bindingsToVariantList(cachedKeybindings_);

    playerShortcuts_.clear();
    for (const auto &def : relay::core::KeybindUtils::defaultPlayerShortcuts()) {
        const QString cur = config_
            ? config_->playerKeybind(def.id)
            : relay::core::KeybindUtils::normalizeQtKey(def.defaultKeybind);
        const QString defCan = relay::core::KeybindUtils::normalizeQtKey(def.defaultKeybind);
        const QList<relay::core::KeybindConflict> cList =
            relay::core::KeybindConflictDetector::conflictsForKey(
                cachedKeybindings_, cur, QStringLiteral("relay.player"), def.id);
        playerShortcuts_.append(QVariantMap{
            {QStringLiteral("id"), def.id},
            {QStringLiteral("label"), def.label},
            {QStringLiteral("description"), def.description},
            {QStringLiteral("defaultKeybind"), defCan},
            {QStringLiteral("currentKeybind"), cur},
            {QStringLiteral("displayKey"), cur.isEmpty() ? QString() : relay::core::KeybindUtils::formatDisplayKey(cur)},
            {QStringLiteral("isCustom"), cur != defCan},
            {QStringLiteral("conflicts"), relay::core::KeybindConflictDetector::conflictsToVariantList(cList)},
        });
    }

    pluginShortcuts_.clear();
    for (const auto &pb : pluginInputs) {
        const QString can = relay::core::KeybindUtils::normalizeQtKey(pb.rawKey);
        const QList<relay::core::KeybindConflict> cList =
            relay::core::KeybindConflictDetector::conflictsForKey(
                cachedKeybindings_, can, pb.pluginId, pb.actionId);
        pluginShortcuts_.append(QVariantMap{
            {QStringLiteral("pluginId"), pb.pluginId},
            {QStringLiteral("pluginName"), pb.pluginName},
            {QStringLiteral("actionId"), pb.actionId},
            {QStringLiteral("actionLabel"), pb.actionLabel},
            {QStringLiteral("rawKey"), pb.rawKey},
            {QStringLiteral("canonicalKey"), can},
            {QStringLiteral("displayKey"), relay::core::KeybindUtils::formatDisplayKey(can)},
            {QStringLiteral("conflicts"), relay::core::KeybindConflictDetector::conflictsToVariantList(cList)},
        });
    }

    emit keybindsChanged();
}

QVariantList PluginManager::conflictsForKey(const QString &rawOrCanonicalKey,
                                            const QString &excludeOwnerId,
                                            const QString &excludeDetail) const {
    const QString can = relay::core::KeybindUtils::normalizeQtKey(rawOrCanonicalKey);
    if (can.isEmpty()) return {};
    const QList<relay::core::KeybindConflict> list =
        relay::core::KeybindConflictDetector::conflictsForKey(
            cachedKeybindings_, can, excludeOwnerId, excludeDetail);
    return relay::core::KeybindConflictDetector::conflictsToVariantList(list);
}

QVariantList PluginManager::conflictsForPluginSetting(const QString &pluginId,
                                                      const QString &settingKey,
                                                      const QString &rawOrCanonicalKey) const {
    const QString can = relay::core::KeybindUtils::normalizeQtKey(rawOrCanonicalKey);
    if (can.isEmpty()) return {};
    QString detail = settingKey;
    for (const PluginManifest &m : manifests_) {
        if (m.id == pluginId) {
            for (const PluginActionDef &act : m.actions) {
                if (act.settingKey == settingKey) {
                    detail = act.id;
                    break;
                }
            }
            break;
        }
    }
    const QList<relay::core::KeybindConflict> list =
        relay::core::KeybindConflictDetector::conflictsForKey(
            cachedKeybindings_, can, pluginId, detail);
    return relay::core::KeybindConflictDetector::conflictsToVariantList(list);
}

QString PluginManager::formatDisplayKey(const QString &keyStr) {
    if (keyStr.trimmed().isEmpty()) return {};
    return relay::core::KeybindUtils::formatDisplayKey(
        relay::core::KeybindUtils::normalizeQtKey(keyStr));
}

QString PluginManager::normalizeQtKey(const QString &keyStr) {
    return relay::core::KeybindUtils::normalizeQtKey(keyStr);
}

QString PluginManager::formatKeySequence(int qtKey, int qtModifiers) {
    if (qtKey == Qt::Key_Control || qtKey == Qt::Key_Shift || qtKey == Qt::Key_Alt ||
        qtKey == Qt::Key_Meta || qtKey == Qt::Key_Super_L || qtKey == Qt::Key_Super_R ||
        qtKey == 0) {
        return {};
    }
    const Qt::KeyboardModifiers mods(qtModifiers & ~Qt::KeypadModifier);
    const QKeySequence seq(QKeyCombination(mods, static_cast<Qt::Key>(qtKey)));
    return seq.toString(QKeySequence::PortableText);
}

QString PluginManager::formatMpvKeySequence(int qtKey, int qtModifiers, const QString &text) {
    return relay::core::KeybindUtils::qtEventToMpvKey(qtKey, qtModifiers, text);
}

bool PluginManager::openUserPluginsDir() const {
    QDir().mkpath(userPluginsDir_);
    return QDesktopServices::openUrl(QUrl::fromLocalFile(userPluginsDir_));
}

}
