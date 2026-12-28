import QtQuick
import QtQuick.Layouts
import "../components"
import "settings"

Item {
    id: root
    required property var theme
    required property var config
    required property var authManager
    required property var appController
    required property var mpvController
    property var themeManager: null
    property var pluginManager: null
    property bool macTitlebarOverlay: false

    property string activeCategory: "account"
    property string expandedPluginId: ""

    signal moveFocusToTopNav()

    readonly property bool wideLayout: root.width >= 760
    readonly property int conflictCount: pluginManager ? pluginManager.keybindConflicts.length : 0
    readonly property int mpvWarnCount: mpvController ? mpvController.configWarnings.length : 0

    onExpandedPluginIdChanged: {
        if (expandedPluginId.length > 0 && activeCategory !== "plugins") {
            activeCategory = "plugins";
        }
    }

    function focusPrimary() {
        scroller.contentY = 0;
        if (activeCategory === "account") {
            accountPane.focusPrimary();
        } else if (navRep.count > 0 && navRep.itemAt(0)) {
            navRep.itemAt(0).forceActiveFocus();
        }
    }

    function ensureVisible(item) {
        if (!item) return;
        var pos = item.mapToItem(paneStack, 0, 0);
        var topY = Math.max(0, pos.y - 24);
        var bottomY = pos.y + item.height + 32;
        if (topY < scroller.contentY) {
            scroller.contentY = topY;
        } else if (bottomY > scroller.contentY + scroller.height) {
            var maxScroll = Math.max(0, scroller.contentHeight - scroller.height);
            scroller.contentY = Math.min(maxScroll, bottomY - scroller.height);
        }
    }

    function selectCategory(catId) {
        if (activeCategory === catId) return;
        activeCategory = catId;
        scroller.contentY = 0;
    }

    readonly property var categories: [
        { id: "account", label: "Account", icon: "person", badge: 0, desc: "Relay server connection and session credentials." },
        { id: "mpv", label: "Player & mpv", icon: "tune", badge: root.mpvWarnCount, desc: "Video backend, Lua scripts, and per-script options." },
        { id: "keybinds", label: "Keybinds", icon: "keyboard", badge: root.conflictCount, desc: "Player shortcuts, Syncplay, and keybind conflict resolution." },
        { id: "appearance", label: "Appearance", icon: "display_settings", badge: 0, desc: "Interface scale and player themes." },
        { id: "plugins", label: "Plugins", icon: "settings", badge: 0, desc: "Built-in and user Relay extensions." }
    ]

    function currentCategoryDesc() {
        for (var i = 0; i < categories.length; ++i) {
            if (categories[i].id === activeCategory) return categories[i].desc;
        }
        return "";
    }

    Rectangle {
        anchors.fill: parent
        color: theme.bgCanvas
    }

    Item {
        anchors.fill: parent
        anchors.topMargin: Math.max(76, Math.max(36, theme.sp(42)) + (root.macTitlebarOverlay ? 50 : 24))

        ColumnLayout {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: Math.min(parent.width - 48, theme.sp(960))
            spacing: 18

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                Text {
                    text: "Settings"
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyHeading
                    font.pixelSize: theme.sp(26)
                    font.bold: true
                }

                Text {
                    text: root.currentCategoryDesc()
                    textFormat: Text.PlainText
                    color: theme.textMuted
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(12)
                }
            }

            // Narrow horizontal pill bar
            Flickable {
                visible: !root.wideLayout
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                height: 40
                contentWidth: narrowRow.implicitWidth
                clip: true

                Row {
                    id: narrowRow
                    spacing: 8
                    Repeater {
                        model: root.categories
                        delegate: Rectangle {
                            required property var modelData
                            readonly property bool active: root.activeCategory === modelData.id
                            implicitWidth: nrRow.implicitWidth + 22
                            height: 36
                            radius: 18
                            color: active ? theme.primaryCtaBg : theme.surfaceDialog
                            border.color: active ? theme.primaryCtaBg : theme.surfaceDialogBorder
                            border.width: 1

                            RowLayout {
                                id: nrRow
                                anchors.centerIn: parent
                                spacing: 6
                                MaterialIcon {
                                    icon: modelData.icon
                                    size: 16
                                    color: active ? theme.primaryCtaFg : theme.textSecondary
                                }
                                Text {
                                    text: modelData.label
                                    textFormat: Text.PlainText
                                    color: active ? theme.primaryCtaFg : theme.textPrimary
                                    font.family: theme.fontFamilyBody
                                    font.pixelSize: 12
                                    font.weight: active ? Font.Bold : Font.DemiBold
                                }
                                Rectangle {
                                    visible: modelData.badge > 0
                                    implicitWidth: Math.max(18, nrBadge.implicitWidth + 8)
                                    height: 18
                                    radius: 9
                                    color: active ? "#22000000" : theme.warningBg
                                    border.color: active ? "transparent" : theme.warningBorder
                                    border.width: 1
                                    Text {
                                        id: nrBadge
                                        anchors.centerIn: parent
                                        text: String(modelData.badge)
                                        textFormat: Text.PlainText
                                        color: active ? theme.primaryCtaFg : "#F5B942"
                                        font.pixelSize: 10
                                        font.bold: true
                                    }
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.selectCategory(modelData.id)
                            }
                        }
                    }
                }
            }

            RowLayout {
                objectName: "settingsBodyRow"
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 22

                // Wide left navigation rail
                ColumnLayout {
                    objectName: "settingsNavRail"
                    visible: root.wideLayout
                    Layout.fillWidth: false
                    Layout.preferredWidth: theme.sp(205)
                    Layout.minimumWidth: theme.sp(205)
                    Layout.maximumWidth: theme.sp(205)
                    Layout.alignment: Qt.AlignTop
                    spacing: 4

                    Repeater {
                        id: navRep
                        model: root.categories
                        delegate: Rectangle {
                            id: navItem
                            required property int index
                            required property var modelData
                            readonly property bool active: root.activeCategory === modelData.id
                            Layout.fillWidth: true
                            height: 40
                            radius: 12
                            color: active ? theme.surfaceActiveRow : (navHover.containsMouse ? theme.surfaceDialog : "transparent")
                            border.color: navItem.activeFocus ? "#FFFFFF" : (active ? theme.surfaceBorder : "transparent")
                            border.width: navItem.activeFocus ? 2 : 1
                            activeFocusOnTab: true
                            Keys.onUpPressed: {
                                if (navItem.index > 0) navRep.itemAt(navItem.index - 1).forceActiveFocus();
                                else root.moveFocusToTopNav();
                            }
                            Keys.onDownPressed: {
                                if (navItem.index + 1 < navRep.count) navRep.itemAt(navItem.index + 1).forceActiveFocus();
                            }
                            Keys.onReturnPressed: root.selectCategory(modelData.id)
                            Keys.onEnterPressed: root.selectCategory(modelData.id)
                            Keys.onSpacePressed: root.selectCategory(modelData.id)

                            Behavior on color { ColorAnimation { duration: theme.animFast } }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                spacing: 10

                                MaterialIcon {
                                    icon: modelData.icon
                                    size: 18
                                    color: active ? theme.textPrimary : theme.textMuted
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.label
                                    textFormat: Text.PlainText
                                    color: active ? theme.textPrimary : theme.textSecondary
                                    font.family: theme.fontFamilyBody
                                    font.pixelSize: theme.sp(13)
                                    font.weight: active ? Font.Bold : Font.DemiBold
                                    elide: Text.ElideRight
                                }

                                Rectangle {
                                    visible: modelData.badge > 0
                                    implicitWidth: Math.max(20, navBadgeTxt.implicitWidth + 10)
                                    height: 18
                                    radius: 9
                                    color: theme.warningBg
                                    border.color: theme.warningBorder
                                    border.width: 1
                                    Text {
                                        id: navBadgeTxt
                                        anchors.centerIn: parent
                                        text: String(modelData.badge)
                                        textFormat: Text.PlainText
                                        color: "#F5B942"
                                        font.pixelSize: 10
                                        font.bold: true
                                    }
                                }
                            }

                            MouseArea {
                                id: navHover
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.selectCategory(modelData.id)
                            }
                        }
                    }
                }

                // Active category content
                Flickable {
                    id: scroller
                    objectName: "settingsScroller"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredWidth: 400
                    Layout.minimumWidth: 0
                    contentWidth: width
                    contentHeight: paneStack.implicitHeight + 48
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true

                    Item {
                        id: paneStack
                        objectName: "settingsPaneStack"
                        width: scroller.width
                        height: implicitHeight
                        implicitHeight: {
                            if (root.activeCategory === "account") return accountPane.implicitHeight;
                            if (root.activeCategory === "mpv") return mpvPane.implicitHeight;
                            if (root.activeCategory === "keybinds") return keybindsPane.implicitHeight;
                            if (root.activeCategory === "appearance") return appearancePane.implicitHeight;
                            return pluginsPane.implicitHeight;
                        }

                        SettingsAccountPane {
                            id: accountPane
                            objectName: "settingsAccountPane"
                            width: parent.width
                            visible: root.activeCategory === "account"
                            theme: root.theme
                            config: root.config
                            authManager: root.authManager
                            appController: root.appController
                            ensureVisibleFn: root.ensureVisible
                            onMoveFocusToTopNav: root.moveFocusToTopNav()
                        }

                        SettingsMpvPane {
                            id: mpvPane
                            objectName: "settingsMpvPane"
                            width: parent.width
                            visible: root.activeCategory === "mpv"
                            theme: root.theme
                            config: root.config
                            appController: root.appController
                            mpvController: root.mpvController
                            pluginManager: root.pluginManager
                            ensureVisibleFn: root.ensureVisible
                            onOpenKeybindsRequested: root.selectCategory("keybinds")
                        }

                        SettingsKeybindsPane {
                            id: keybindsPane
                            objectName: "settingsKeybindsPane"
                            width: parent.width
                            visible: root.activeCategory === "keybinds"
                            theme: root.theme
                            config: root.config
                            mpvController: root.mpvController
                            pluginManager: root.pluginManager
                            ensureVisibleFn: root.ensureVisible
                            onOpenPluginsRequested: root.selectCategory("plugins")
                        }

                        SettingsAppearancePane {
                            id: appearancePane
                            objectName: "settingsAppearancePane"
                            width: parent.width
                            visible: root.activeCategory === "appearance"
                            theme: root.theme
                            config: root.config
                            appController: root.appController
                            themeManager: root.themeManager
                            ensureVisibleFn: root.ensureVisible
                        }

                        SettingsPluginsPane {
                            id: pluginsPane
                            objectName: "settingsPluginsPane"
                            width: parent.width
                            visible: root.activeCategory === "plugins"
                            theme: root.theme
                            appController: root.appController
                            pluginManager: root.pluginManager
                            ensureVisibleFn: root.ensureVisible
                            expandedPluginId: root.expandedPluginId
                            onToggleExpandRequested: function(pluginId) {
                                root.expandedPluginId = (root.expandedPluginId === pluginId) ? "" : pluginId;
                            }
                        }
                    }
                }
            }
        }
    }
}
