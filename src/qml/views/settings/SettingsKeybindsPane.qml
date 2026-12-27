import QtQuick
import QtQuick.Layouts
import "../../components"

ColumnLayout {
    id: root
    required property var theme
    required property var config
    required property var mpvController
    property var pluginManager: null
    property var ensureVisibleFn: null

    signal openPluginsRequested()

    readonly property var conflicts: pluginManager ? pluginManager.keybindConflicts : []
    readonly property var playerShortcuts: pluginManager ? pluginManager.playerShortcuts : []
    readonly property var pluginShortcuts: pluginManager ? pluginManager.pluginShortcuts : []

    function ensureVis(item) {
        if (ensureVisibleFn) ensureVisibleFn(item);
    }

    spacing: 16

    // 1. Conflict Banner Card
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: bannerCol.implicitHeight + 28
        radius: theme.radiusDialog
        color: root.conflicts.length > 0 ? theme.warningBg : theme.surfaceDialog
        border.color: root.conflicts.length > 0 ? theme.warningBorder : theme.surfaceDialogBorder
        border.width: 1

        ColumnLayout {
            id: bannerCol
            anchors.fill: parent
            anchors.margins: 16
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                MaterialIcon {
                    icon: root.conflicts.length > 0 ? "warning" : "check_circle"
                    size: 18
                    color: root.conflicts.length > 0 ? "#F5B942" : "#57D996"
                }

                Text {
                    Layout.fillWidth: true
                    text: root.conflicts.length > 0
                          ? (root.conflicts.length + " Keybind Conflict" + (root.conflicts.length > 1 ? "s" : "") + " Detected")
                          : "All Keybinds Clean — No Conflicts Detected"
                    textFormat: Text.PlainText
                    color: root.conflicts.length > 0 ? "#F5B942" : theme.textPrimary
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(13)
                    font.bold: true
                }
            }

            Repeater {
                model: root.conflicts
                delegate: Text {
                    required property var modelData
                    Layout.fillWidth: true
                    text: "• " + String(modelData.summary || "")
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(12)
                    wrapMode: Text.WordWrap
                }
            }
        }
    }

    // 2. Rebindable Built-in Player Shortcuts
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: playerCol.implicitHeight + 36
        radius: theme.radiusDialog
        color: theme.surfaceDialog
        border.color: theme.surfaceDialogBorder
        border.width: 1

        ColumnLayout {
            id: playerCol
            anchors.fill: parent
            anchors.margins: 18
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Text {
                    Layout.fillWidth: true
                    text: "Built-in Player Shortcuts"
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(14)
                    font.bold: true
                }

                Rectangle {
                    implicitWidth: resetAllLbl.implicitWidth + 18
                    height: 28
                    radius: 14
                    color: theme.surfaceElevated
                    border.color: theme.surfaceBorder
                    border.width: 1
                    Text {
                        id: resetAllLbl
                        anchors.centerIn: parent
                        text: "Reset All"
                        textFormat: Text.PlainText
                        color: theme.textSecondary
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: config.resetAllPlayerKeybinds()
                    }
                }
            }

            Repeater {
                model: root.playerShortcuts
                delegate: ColumnLayout {
                    id: shRow
                    required property var modelData
                    readonly property string actionId: modelData.id || ""
                    readonly property string currentKey: modelData.currentKeybind || ""
                    readonly property string displayKey: modelData.displayKey || ""
                    readonly property var rowConflicts: modelData.conflicts || []
                    property bool recording: false

                    Layout.fillWidth: true
                    spacing: 4

                    Rectangle { Layout.fillWidth: true; height: 1; color: "#1AFFFFFF" }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 6
                        Layout.bottomMargin: 4
                        spacing: 10

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Text {
                                text: modelData.label || shRow.actionId
                                textFormat: Text.PlainText
                                color: theme.textPrimary
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(13)
                                font.weight: Font.DemiBold
                            }
                            Text {
                                text: modelData.description || ""
                                textFormat: Text.PlainText
                                color: theme.textMuted
                                font.family: theme.fontFamilyBody
                                font.pixelSize: 11
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        Rectangle {
                            id: recBtn
                            readonly property bool isKeyRecorder: shRow.recording
                            implicitWidth: Math.max(112, recLbl.implicitWidth + 24)
                            height: 32
                            radius: 8
                            color: shRow.recording ? theme.surfaceActiveRow : theme.surfaceElevated
                            border.color: shRow.recording
                                          ? theme.accent
                                          : (shRow.rowConflicts.length > 0 ? "#F5B942" : theme.surfaceBorder)
                            border.width: 1
                            focus: shRow.recording
                            onActiveFocusChanged: if (!activeFocus) shRow.recording = false

                            Text {
                                id: recLbl
                                anchors.centerIn: parent
                                text: shRow.recording
                                      ? "Press key..."
                                      : (shRow.displayKey.length > 0 ? shRow.displayKey : "Unbound")
                                textFormat: Text.PlainText
                                color: shRow.displayKey.length > 0 || shRow.recording ? theme.textPrimary : theme.textMuted
                                font.family: theme.fontFamilyBody
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                            }

                            Keys.onPressed: function(event) {
                                if (!shRow.recording) return;
                                event.accepted = true;
                                if (event.key === Qt.Key_Escape) {
                                    shRow.recording = false;
                                    return;
                                }
                                if (root.pluginManager) {
                                    var seq = root.pluginManager.formatKeySequence(event.key, event.modifiers);
                                    if (seq.length > 0) {
                                        shRow.recording = false;
                                        config.setPlayerKeybind(shRow.actionId, seq);
                                    }
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    shRow.recording = !shRow.recording;
                                    if (shRow.recording) recBtn.forceActiveFocus();
                                }
                            }
                        }

                        Rectangle {
                            visible: shRow.currentKey.length > 0
                            implicitWidth: 50; height: 32; radius: 8
                            color: theme.surfaceElevated
                            border.color: theme.surfaceBorder
                            border.width: 1
                            Text {
                                anchors.centerIn: parent
                                text: "Clear"
                                textFormat: Text.PlainText
                                color: theme.textMuted
                                font.pixelSize: 11
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: config.setPlayerKeybind(shRow.actionId, "")
                            }
                        }

                        Rectangle {
                            visible: Boolean(modelData.isCustom)
                            implicitWidth: 52; height: 32; radius: 8
                            color: theme.surfaceElevated
                            border.color: theme.surfaceBorder
                            border.width: 1
                            Text {
                                anchors.centerIn: parent
                                text: "Reset"
                                textFormat: Text.PlainText
                                color: theme.textSecondary
                                font.pixelSize: 11
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: config.resetPlayerKeybind(shRow.actionId)
                            }
                        }
                    }

                    RowLayout {
                        visible: shRow.rowConflicts.length > 0
                        Layout.fillWidth: true
                        Layout.bottomMargin: 4
                        spacing: 6
                        MaterialIcon { icon: "warning"; size: 13; color: "#F5B942" }
                        Text {
                            Layout.fillWidth: true
                            text: shRow.rowConflicts.length > 0 ? String(shRow.rowConflicts[0].summary || "") : ""
                            textFormat: Text.PlainText
                            color: "#F5B942"
                            font.pixelSize: 11
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }
        }
    }

    // 4. Plugin & mpv Bindings Overview
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: extCol.implicitHeight + 36
        radius: theme.radiusDialog
        color: theme.surfaceDialog
        border.color: theme.surfaceDialogBorder
        border.width: 1

        ColumnLayout {
            id: extCol
            anchors.fill: parent
            anchors.margins: 18
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Text {
                    Layout.fillWidth: true
                    text: "Plugin & mpv Bindings"
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(14)
                    font.bold: true
                }

                Rectangle {
                    implicitWidth: editPlugLbl.implicitWidth + 18
                    height: 28
                    radius: 14
                    color: theme.surfaceElevated
                    border.color: theme.surfaceBorder
                    border.width: 1
                    Text {
                        id: editPlugLbl
                        anchors.centerIn: parent
                        text: "Configure Plugins"
                        textFormat: Text.PlainText
                        color: theme.textSecondary
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.openPluginsRequested()
                    }
                }
            }

            Repeater {
                model: root.pluginShortcuts
                delegate: RowLayout {
                    required property var modelData
                    readonly property bool hasConflict: (modelData.conflicts || []).length > 0
                    Layout.fillWidth: true
                    spacing: 10

                    Text {
                        Layout.fillWidth: true
                        text: modelData.pluginName + " · " + modelData.actionLabel
                        textFormat: Text.PlainText
                        color: theme.textSecondary
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        implicitWidth: psKeyLbl.implicitWidth + 14
                        height: 24
                        radius: 6
                        color: hasConflict ? theme.warningBg : theme.surfaceElevated
                        border.color: hasConflict ? theme.warningBorder : theme.surfaceBorder
                        border.width: 1
                        Text {
                            id: psKeyLbl
                            anchors.centerIn: parent
                            text: modelData.displayKey || modelData.rawKey
                            textFormat: Text.PlainText
                            color: hasConflict ? "#F5B942" : theme.textPrimary
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                    }
                }
            }
        }
    }
}
