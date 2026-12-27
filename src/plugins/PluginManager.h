#pragma once

#include "core/Config.h"
#include "core/KeybindConflictDetector.h"
#include "core/PlaybackCoordinator.h"
#include "core/SecretStore.h"
#include "player/MpvController.h"
#include "plugins/PluginBridge.h"
#include "plugins/PluginTypes.h"
#include "plugins/ThemeManager.h"
#include "ui/AppController.h"

#include <QHash>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <memory>

namespace relay::plugins {

class PluginManager final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList plugins READ plugins NOTIFY pluginsChanged)
    Q_PROPERTY(QVariantList activeSidebars READ activeSidebars NOTIFY activePluginsChanged)
    Q_PROPERTY(QVariantList activeOsdOverlays READ activeOsdOverlays NOTIFY activePluginsChanged)
    Q_PROPERTY(QVariantList activeEntryPlugins READ activeEntryPlugins NOTIFY activePluginsChanged)
    Q_PROPERTY(QStringList discoveryWarnings READ discoveryWarnings NOTIFY pluginsChanged)
    Q_PROPERTY(QString userPluginsDir READ userPluginsDir CONSTANT)
    Q_PROPERTY(QVariantList keybindConflicts READ keybindConflicts NOTIFY keybindsChanged)
    Q_PROPERTY(QVariantList allKeybindings READ allKeybindings NOTIFY keybindsChanged)
    Q_PROPERTY(QVariantList playerShortcuts READ playerShortcuts NOTIFY keybindsChanged)
    Q_PROPERTY(QVariantList pluginShortcuts READ pluginShortcuts NOTIFY keybindsChanged)

public:
    PluginManager(relay::core::Config *config,
                  std::shared_ptr<relay::core::SecretStore> secrets,
                  relay::core::PlaybackCoordinator *playback,
                  relay::player::MpvController *mpv,
                  relay::ui::AppController *app,
                  ThemeManager *themeManager,
                  QNetworkAccessManager *nam = nullptr,
                  QObject *parent = nullptr);
    ~PluginManager() override;

    static QString defaultBuiltInPluginsDir();
    static QString defaultUserPluginsDir();
    static QString defaultPluginDataRoot();

    void setDirectories(const QString &builtInDir, const QString &userDir, const QString &dataRoot);
    Q_INVOKABLE void reloadPlugins();

    QVariantList plugins() const { return pluginsModel_; }
    QVariantList activeSidebars() const { return activeSidebars_; }
    QVariantList activeOsdOverlays() const { return activeOsdOverlays_; }
    QVariantList activeEntryPlugins() const { return activeEntryPlugins_; }
    QStringList discoveryWarnings() const { return discoveryWarnings_; }
    QString userPluginsDir() const { return userPluginsDir_; }
    QVariantList keybindConflicts() const { return keybindConflicts_; }
    QVariantList allKeybindings() const { return allKeybindings_; }
    QVariantList playerShortcuts() const { return playerShortcuts_; }
    QVariantList pluginShortcuts() const { return pluginShortcuts_; }

    Q_INVOKABLE bool isPluginEnabled(const QString &pluginId) const;
    Q_INVOKABLE void setPluginEnabled(const QString &pluginId, bool enabled);
    Q_INVOKABLE QObject *bridgeForPlugin(const QString &pluginId);
    Q_INVOKABLE bool dispatchKeyEvent(int qtKey, int qtModifiers);
    Q_INVOKABLE bool dispatchPlayerKeyEvent(int qtKey,
                                            int qtModifiers,
                                            const QString &text = QString(),
                                            bool isAutoRepeat = false);
    Q_INVOKABLE QString matchingPlayerAction(int qtKey,
                                             int qtModifiers,
                                             const QString &text = QString()) const;
    Q_INVOKABLE QVariantList conflictsForKey(const QString &rawOrCanonicalKey,
                                             const QString &excludeOwnerId = QString(),
                                             const QString &excludeDetail = QString()) const;
    Q_INVOKABLE QVariantList conflictsForPluginSetting(const QString &pluginId,
                                                       const QString &settingKey,
                                                       const QString &rawOrCanonicalKey) const;
    Q_INVOKABLE static QString formatDisplayKey(const QString &keyStr);
    Q_INVOKABLE static QString normalizeQtKey(const QString &keyStr);
    Q_INVOKABLE static QString formatKeySequence(int qtKey, int qtModifiers);
    Q_INVOKABLE static QString formatMpvKeySequence(int qtKey, int qtModifiers, const QString &text = QString());
    Q_INVOKABLE bool openUserPluginsDir() const;
    Q_INVOKABLE bool sendSidecarMessage(const QString &pluginId, const QJsonObject &message);
    Q_INVOKABLE bool isSidecarRunning(const QString &pluginId) const;

signals:
    void pluginsChanged();
    void activePluginsChanged();
    void keybindsChanged();
    void sidebarVisibilityRequested(const QString &pluginId, int mode);
    void sidecarMessageReceived(const QString &pluginId, const QJsonObject &message);

private:
    void scanDirectory(const QString &dirPath, bool isBuiltin, QHash<QString, PluginManifest> &byId);
    void rebuildPluginState();
    void rebuildKeybindState();
    QList<relay::core::PluginKeybindInput> collectPluginKeybindInputs() const;
    bool canTriggerAction(const PluginManifest &manifest, const PluginActionDef &act, bool isAutoRepeat) const;
    void syncSidecarProcesses();
    void stopAllSidecars();
    static void stopSidecarProcess(QProcess *proc);

    relay::core::Config *config_ = nullptr;
    std::shared_ptr<relay::core::SecretStore> secrets_;
    relay::core::PlaybackCoordinator *playback_ = nullptr;
    relay::player::MpvController *mpv_ = nullptr;
    relay::ui::AppController *app_ = nullptr;
    ThemeManager *themeManager_ = nullptr;
    QNetworkAccessManager *nam_ = nullptr;

    QString builtInPluginsDir_;
    QString userPluginsDir_;
    QString pluginDataRoot_;

    QList<PluginManifest> manifests_;
    QHash<QString, PluginBridge *> bridges_;
    QHash<QString, QProcess *> sidecarProcesses_;
    QVariantList pluginsModel_;
    QVariantList activeSidebars_;
    QVariantList activeOsdOverlays_;
    QVariantList activeEntryPlugins_;
    QStringList baseDiscoveryWarnings_;
    QStringList sidecarWarnings_;
    QStringList discoveryWarnings_;

    QList<relay::core::KeybindEntry> cachedKeybindings_;
    QVariantList keybindConflicts_;
    QVariantList allKeybindings_;
    QVariantList playerShortcuts_;
    QVariantList pluginShortcuts_;
};

}
