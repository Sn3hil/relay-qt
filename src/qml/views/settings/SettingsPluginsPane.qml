import QtQuick
import QtQuick.Layouts
import "../../components"

ColumnLayout {
    id: root
    required property var theme
    required property var appController
    property var pluginManager: null
    property var ensureVisibleFn: null
    property string expandedPluginId: ""
    signal toggleExpandRequested(string pluginId)

    function ensureVis(item) {
        if (ensureVisibleFn) ensureVisibleFn(item);
    }

    spacing: 14

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: hdrCol.implicitHeight + 28
        radius: theme.radiusDialog
        color: theme.surfaceDialog
        border.color: theme.surfaceDialogBorder
        border.width: 1

        ColumnLayout {
            id: hdrCol
            anchors.fill: parent
            anchors.margins: 16
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        text: "Extension Plugins"
                        textFormat: Text.PlainText
                        color: theme.textPrimary
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(14)
                        font.bold: true
                    }
                    Text {
                        text: pluginManager ? pluginManager.userPluginsDir : ""
                        textFormat: Text.PlainText
                        color: theme.textMuted
                        font.family: theme.fontFamilyBody
                        font.pixelSize: 11
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }
                }

                Rectangle {
                    id: openDirBtn
                    implicitWidth: openDirLbl.implicitWidth + 18
                    height: 32
                    radius: 10
                    color: theme.surfaceElevated
                    border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorder
                    border.width: activeFocus ? 2 : 1
                    activeFocusOnTab: true
                    onActiveFocusChanged: if (activeFocus) root.ensureVis(openDirBtn)
                    Keys.onReturnPressed: if (pluginManager) pluginManager.openUserPluginsDir()
                    Text {
                        id: openDirLbl
                        anchors.centerIn: parent
                        text: "Open Folder"
                        textFormat: Text.PlainText
                        color: theme.textPrimary
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: if (pluginManager) pluginManager.openUserPluginsDir()
                    }
                }

                Rectangle {
                    id: reloadPlugBtn
                    implicitWidth: reloadLbl.implicitWidth + 18
                    height: 32
                    radius: 10
                    color: theme.surfaceElevated
                    border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorder
                    border.width: activeFocus ? 2 : 1
                    activeFocusOnTab: true
                    onActiveFocusChanged: if (activeFocus) root.ensureVis(reloadPlugBtn)
                    Keys.onReturnPressed: if (pluginManager) pluginManager.reloadPlugins()
                    Text {
                        id: reloadLbl
                        anchors.centerIn: parent
                        text: "Reload"
                        textFormat: Text.PlainText
                        color: theme.textPrimary
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: if (pluginManager) pluginManager.reloadPlugins()
                    }
                }
            }

            Repeater {
                model: pluginManager ? pluginManager.discoveryWarnings : []
                delegate: RowLayout {
                    required property string modelData
                    Layout.fillWidth: true
                    spacing: 6
                    MaterialIcon { icon: "warning"; size: 14; color: "#F5B942" }
                    Text {
                        Layout.fillWidth: true
                        text: modelData
                        textFormat: Text.PlainText
                        color: "#F5B942"
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }
    }

    Text {
        visible: !pluginManager || pluginManager.plugins.length === 0
        text: "No extension plugins discovered."
        textFormat: Text.PlainText
        color: theme.textMuted
        font.pixelSize: theme.sp(13)
    }

    Repeater {
        model: pluginManager ? pluginManager.plugins : []
        delegate: Rectangle {
            required property var modelData
            readonly property bool expanded: root.expandedPluginId === modelData.id
            readonly property var bridge: (expanded && pluginManager) ? pluginManager.bridgeForPlugin(modelData.id) : null

            Layout.fillWidth: true
            implicitHeight: pCardCol.implicitHeight + 32
            radius: theme.radiusDialog
            color: theme.surfaceDialog
            border.color: expanded ? theme.surfaceBorderStrong : theme.surfaceDialogBorder
            border.width: 1

            ColumnLayout {
                id: pCardCol
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3

                        RowLayout {
                            spacing: 8
                            Text {
                                text: modelData.name
                                textFormat: Text.PlainText
                                color: theme.textPrimary
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(14)
                                font.bold: true
                            }
                            Text {
                                text: "v" + modelData.version + (modelData.isBuiltin ? " · Built-in" : "")
                                textFormat: Text.PlainText
                                color: theme.textMuted
                                font.pixelSize: 11
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: modelData.description
                            textFormat: Text.PlainText
                            color: theme.textSecondary
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            visible: modelData.permissions && modelData.permissions.length > 0
                            Layout.fillWidth: true
                            text: "Permissions: " + (modelData.permissions ? modelData.permissions.join(", ") : "")
                            textFormat: Text.PlainText
                            color: theme.textMuted
                            font.pixelSize: 11
                            wrapMode: Text.WordWrap
                        }
                    }

                    Rectangle {
                        id: cfgBtn
                        visible: modelData.hasSettings
                        implicitWidth: cfgBtnLbl.implicitWidth + 18
                        height: 28
                        radius: 14
                        color: expanded ? theme.primaryCtaBg : theme.surfaceElevated
                        border.color: activeFocus ? "#FFFFFF" : (expanded ? theme.primaryCtaBg : theme.surfaceBorder)
                        border.width: activeFocus ? 2 : 1
                        activeFocusOnTab: visible
                        onActiveFocusChanged: if (activeFocus) root.ensureVis(cfgBtn)
                        Keys.onReturnPressed: root.toggleExpandRequested(modelData.id)

                        Text {
                            id: cfgBtnLbl
                            anchors.centerIn: parent
                            text: expanded ? "Hide" : "Configure"
                            textFormat: Text.PlainText
                            color: expanded ? theme.primaryCtaFg : theme.textPrimary
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.toggleExpandRequested(modelData.id)
                        }
                    }

                    Rectangle {
                        id: toggleBtn
                        width: 42; height: 24; radius: 12
                        color: modelData.enabled ? theme.primaryCtaBg : theme.surfaceElevated
                        border.color: activeFocus ? "#FFFFFF" : (modelData.enabled ? theme.primaryCtaBg : theme.surfaceBorder)
                        border.width: activeFocus ? 2 : 1
                        activeFocusOnTab: true
                        onActiveFocusChanged: if (activeFocus) root.ensureVis(toggleBtn)
                        Keys.onReturnPressed: pluginManager.setPluginEnabled(modelData.id, !modelData.enabled)

                        Rectangle {
                            width: 18; height: 18; radius: 9
                            anchors.verticalCenter: parent.verticalCenter
                            x: modelData.enabled ? 21 : 3
                            color: modelData.enabled ? theme.primaryCtaFg : theme.textSecondary
                            Behavior on x { NumberAnimation { duration: 120 } }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: pluginManager.setPluginEnabled(modelData.id, !modelData.enabled)
                        }
                    }
                }

                Rectangle {
                    visible: expanded
                    Layout.fillWidth: true
                    height: 1
                    color: "#1AFFFFFF"
                }

                Loader {
                    visible: expanded && Boolean(modelData.settingsQmlUrl)
                    active: expanded && Boolean(modelData.settingsQmlUrl)
                    Layout.fillWidth: true
                    Component.onCompleted: {
                        if (active) setSource(modelData.settingsQmlUrl, { pluginApi: bridge });
                    }
                    onActiveChanged: {
                        if (active && status === Loader.Null) {
                            setSource(modelData.settingsQmlUrl, { pluginApi: bridge });
                        }
                    }
                    onLoaded: {
                        if (item && item.hasOwnProperty("theme")) {
                            item.theme = Qt.binding(function() { return root.theme; });
                        }
                    }
                }

                Loader {
                    visible: expanded && !Boolean(modelData.settingsQmlUrl) && modelData.settingsSchema.length > 0
                    active: expanded && !Boolean(modelData.settingsQmlUrl) && modelData.settingsSchema.length > 0
                    Layout.fillWidth: true
                    sourceComponent: Component {
                        PluginSettingsForm {
                            theme: root.theme
                            schema: modelData.settingsSchema || []
                            pluginApi: bridge
                            pluginManager: root.pluginManager
                            appController: root.appController
                        }
                    }
                }
            }
        }
    }
}
