import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import "../../components"

ColumnLayout {
    id: root
    required property var theme
    required property var config
    required property var appController
    required property var mpvController
    property var pluginManager: null
    property var ensureVisibleFn: null

    property bool showAdvancedDiagnostics: false
    property bool showEffectiveMpv: false

    signal openKeybindsRequested()

    function ensureVis(item) {
        if (ensureVisibleFn) ensureVisibleFn(item);
    }

    FileDialog {
        id: mpvConfPicker
        title: "Select mpv.conf"
        nameFilters: ["mpv config (*.conf)", "All files (*)"]
        onAccepted: {
            config.mpvCustomConfigPath = appController.localPathFromUrl(selectedFile);
            config.mpvConfigMode = 2;
        }
    }

    spacing: 16

    // 1. Config Source + Playback Essentials
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: baseCol.implicitHeight + 36
        radius: theme.radiusDialog
        color: theme.surfaceDialog
        border.color: theme.surfaceDialogBorder
        border.width: 1

        ColumnLayout {
            id: baseCol
            anchors.fill: parent
            anchors.margins: 18
            spacing: 16

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    text: "Configuration Source"
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(14)
                    font.bold: true
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Repeater {
                        id: mpvModeRep
                        model: [
                            { id: 0, label: "Built-in Defaults" },
                            { id: 1, label: "System ~/.config/mpv/mpv.conf" },
                            { id: 2, label: "Custom mpv.conf" }
                        ]
                        delegate: Rectangle {
                            id: mpvModeBtn
                            required property int index
                            required property var modelData
                            readonly property bool active: config.mpvConfigMode === modelData.id
                            Layout.fillWidth: true
                            height: 36
                            radius: theme.radiusOption
                            color: active ? theme.primaryCtaBg : theme.surfaceElevated
                            border.color: mpvModeBtn.activeFocus ? "#FFFFFF" : (active ? theme.primaryCtaBg : theme.surfaceBorder)
                            border.width: mpvModeBtn.activeFocus ? 2 : 1
                            activeFocusOnTab: true
                            onActiveFocusChanged: if (activeFocus) root.ensureVis(mpvModeBtn)
                            Keys.onLeftPressed: if (mpvModeBtn.index > 0) mpvModeRep.itemAt(mpvModeBtn.index - 1).forceActiveFocus()
                            Keys.onRightPressed: if (mpvModeBtn.index + 1 < mpvModeRep.count) mpvModeRep.itemAt(mpvModeBtn.index + 1).forceActiveFocus()
                            Keys.onReturnPressed: config.mpvConfigMode = mpvModeBtn.modelData.id
                            Keys.onEnterPressed: config.mpvConfigMode = mpvModeBtn.modelData.id
                            Keys.onSpacePressed: config.mpvConfigMode = mpvModeBtn.modelData.id

                            Text {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                                text: modelData.label
                                textFormat: Text.PlainText
                                color: active ? theme.primaryCtaFg : theme.textPrimary
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(12)
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: config.mpvConfigMode = mpvModeBtn.modelData.id
                            }
                        }
                    }
                }

                RowLayout {
                    visible: config.mpvConfigMode === 2
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    spacing: 10

                    Rectangle {
                        Layout.fillWidth: true
                        height: 36
                        radius: 10
                        color: theme.surfaceElevated
                        border.color: theme.surfaceBorder
                        border.width: 1
                        Text {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            verticalAlignment: Text.AlignVCenter
                            text: config.mpvCustomConfigPath || "No mpv.conf selected"
                            textFormat: Text.PlainText
                            color: config.mpvCustomConfigPath ? theme.textPrimary : theme.textMuted
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(12)
                            elide: Text.ElideMiddle
                        }
                    }

                    Rectangle {
                        id: pickFileBtn
                        implicitWidth: 104
                        height: 36
                        radius: 10
                        color: pickHover.containsMouse ? theme.surfaceActiveRow : theme.surfaceElevated
                        border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorderStrong
                        border.width: activeFocus ? 2 : 1
                        activeFocusOnTab: config.mpvConfigMode === 2
                        onActiveFocusChanged: if (activeFocus) root.ensureVis(pickFileBtn)
                        Keys.onReturnPressed: mpvConfPicker.open()
                        Keys.onEnterPressed: mpvConfPicker.open()
                        Keys.onSpacePressed: mpvConfPicker.open()
                        Text {
                            anchors.centerIn: parent
                            text: "Browse..."
                            textFormat: Text.PlainText
                            color: theme.textPrimary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(12)
                            font.weight: Font.DemiBold
                        }
                        MouseArea {
                            id: pickHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: mpvConfPicker.open()
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: "#1AFFFFFF" }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    text: "Hardware Decoding"
                    textFormat: Text.PlainText
                    color: theme.textSecondary
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(12)
                    font.weight: Font.DemiBold
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6
                    Repeater {
                        id: hwdecRep
                        model: ["auto-safe", "auto", "vaapi", "videotoolbox", "no"]
                        delegate: Rectangle {
                            id: hwBtn
                            required property int index
                            required property string modelData
                            readonly property bool active: config.mpvHwdec === modelData
                            implicitWidth: hwLbl.implicitWidth + 18
                            height: 30
                            radius: 8
                            color: active ? theme.surfaceActiveRow : theme.surfaceElevated
                            border.color: hwBtn.activeFocus ? "#FFFFFF" : (active ? theme.textPrimary : theme.surfaceBorder)
                            border.width: hwBtn.activeFocus ? 2 : 1
                            activeFocusOnTab: true
                            onActiveFocusChanged: if (activeFocus) root.ensureVis(hwBtn)
                            Keys.onLeftPressed: if (hwBtn.index > 0) hwdecRep.itemAt(hwBtn.index - 1).forceActiveFocus()
                            Keys.onRightPressed: if (hwBtn.index + 1 < hwdecRep.count) hwdecRep.itemAt(hwBtn.index + 1).forceActiveFocus()
                            Keys.onReturnPressed: config.mpvHwdec = hwBtn.modelData
                            Keys.onEnterPressed: config.mpvHwdec = hwBtn.modelData
                            Keys.onSpacePressed: config.mpvHwdec = hwBtn.modelData
                            Text {
                                id: hwLbl
                                anchors.centerIn: parent
                                text: modelData
                                textFormat: Text.PlainText
                                color: theme.textPrimary
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(12)
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: config.mpvHwdec = hwBtn.modelData
                            }
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: "#1AFFFFFF" }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Text {
                        text: "Subtitle Languages (slang)"
                        textFormat: Text.PlainText
                        color: theme.textSecondary
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(12)
                        font.weight: Font.DemiBold
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        height: 36
                        radius: 10
                        color: theme.surfaceElevated
                        border.color: slangInput.activeFocus ? "#FFFFFF" : theme.surfaceBorder
                        border.width: slangInput.activeFocus ? 2 : 1
                        TextInput {
                            id: slangInput
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            verticalAlignment: TextInput.AlignVCenter
                            color: theme.textPrimary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(13)
                            activeFocusOnTab: true
                            text: config.mpvSubLang
                            onActiveFocusChanged: if (activeFocus) root.ensureVis(slangInput)
                            onEditingFinished: config.mpvSubLang = text
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Text {
                        text: "Audio Languages (alang)"
                        textFormat: Text.PlainText
                        color: theme.textSecondary
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(12)
                        font.weight: Font.DemiBold
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        height: 36
                        radius: 10
                        color: theme.surfaceElevated
                        border.color: alangInput.activeFocus ? "#FFFFFF" : theme.surfaceBorder
                        border.width: alangInput.activeFocus ? 2 : 1
                        TextInput {
                            id: alangInput
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            verticalAlignment: TextInput.AlignVCenter
                            color: theme.textPrimary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(13)
                            activeFocusOnTab: true
                            text: config.mpvAudioLang
                            onActiveFocusChanged: if (activeFocus) root.ensureVis(alangInput)
                            onEditingFinished: config.mpvAudioLang = text
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: "#1AFFFFFF" }

            RowLayout {
                Layout.fillWidth: true
                spacing: 14

                Text {
                    text: "Startup Volume (" + config.mpvVolume + "%)"
                    textFormat: Text.PlainText
                    color: theme.textSecondary
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(12)
                    font.weight: Font.DemiBold
                }

                Item {
                    id: volSlider
                    Layout.fillWidth: true
                    height: 24
                    activeFocusOnTab: true
                    onActiveFocusChanged: if (activeFocus) root.ensureVis(volSlider)
                    Keys.onLeftPressed: config.mpvVolume = Math.max(0, config.mpvVolume - 5)
                    Keys.onRightPressed: config.mpvVolume = Math.min(150, config.mpvVolume + 5)

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width; height: 5; radius: 2.5
                        color: theme.surfaceElevated
                        border.color: volSlider.activeFocus ? "#FFFFFF" : "transparent"
                        border.width: volSlider.activeFocus ? 1 : 0
                        Rectangle {
                            height: parent.height; radius: 2.5
                            width: parent.width * Math.min(1.0, config.mpvVolume / 150.0)
                            color: theme.accent
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        preventStealing: true
                        cursorShape: Qt.PointingHandCursor
                        onPressed: function(m) { config.mpvVolume = Math.round(Math.max(0, Math.min(150, (m.x / Math.max(1, width)) * 150))); }
                        onPositionChanged: function(m) { if (pressed) config.mpvVolume = Math.round(Math.max(0, Math.min(150, (m.x / Math.max(1, width)) * 150))); }
                    }
                }

                Rectangle {
                    id: muteBtn
                    implicitWidth: 82; height: 30; radius: 15
                    color: config.mpvMute ? theme.primaryCtaBg : theme.surfaceElevated
                    border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorder
                    border.width: activeFocus ? 2 : 1
                    activeFocusOnTab: true
                    onActiveFocusChanged: if (activeFocus) root.ensureVis(muteBtn)
                    Keys.onReturnPressed: config.mpvMute = !config.mpvMute
                    Keys.onEnterPressed: config.mpvMute = !config.mpvMute
                    Keys.onSpacePressed: config.mpvMute = !config.mpvMute
                    Text {
                        anchors.centerIn: parent
                        text: config.mpvMute ? "Muted" : "Mute Off"
                        textFormat: Text.PlainText
                        color: config.mpvMute ? theme.primaryCtaFg : theme.textSecondary
                        font.pixelSize: theme.sp(12)
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: config.mpvMute = !config.mpvMute
                    }
                }
            }
        }
    }

    // 2. Collapsed-by-default Advanced & Diagnostics Card
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: advCol.implicitHeight + 28
        radius: theme.radiusDialog
        color: theme.surfaceDialog
        border.color: theme.surfaceDialogBorder
        border.width: 1

        ColumnLayout {
            id: advCol
            anchors.fill: parent
            anchors.margins: 16
            spacing: 12

            Item {
                Layout.fillWidth: true
                implicitHeight: Math.max(24, advHdrRow.implicitHeight)

                RowLayout {
                    id: advHdrRow
                    anchors.fill: parent
                    spacing: 10

                    Text {
                        Layout.fillWidth: true
                        text: "Advanced Options & Diagnostics"
                        textFormat: Text.PlainText
                        color: theme.textPrimary
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(13)
                        font.weight: Font.DemiBold
                    }

                    Rectangle {
                        visible: Boolean(mpvController) && mpvController.configWarnings.length > 0
                        implicitWidth: warnBadge.implicitWidth + 14
                        height: 22
                        radius: 11
                        color: theme.warningBg
                        border.color: theme.warningBorder
                        border.width: 1
                        Text {
                            id: warnBadge
                            anchors.centerIn: parent
                            text: mpvController ? (mpvController.configWarnings.length + " warnings") : ""
                            textFormat: Text.PlainText
                            color: "#F5B942"
                            font.pixelSize: 11
                        }
                    }

                    MaterialIcon {
                        icon: root.showAdvancedDiagnostics ? "expand_less" : "expand_more"
                        size: 20
                        color: theme.textSecondary
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.showAdvancedDiagnostics = !root.showAdvancedDiagnostics
                }
            }

            ColumnLayout {
                visible: root.showAdvancedDiagnostics
                Layout.fillWidth: true
                spacing: 12

                Rectangle { Layout.fillWidth: true; height: 1; color: "#1AFFFFFF" }

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        text: "Extra mpv Options (key=value, one per line)"
                        textFormat: Text.PlainText
                        color: theme.textSecondary
                        font.pixelSize: theme.sp(12)
                    }
                    Rectangle {
                        id: applyOptsBtn
                        implicitWidth: 92; height: 28; radius: 8
                        color: theme.surfaceElevated
                        border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorder
                        border.width: activeFocus ? 2 : 1
                        activeFocusOnTab: root.showAdvancedDiagnostics
                        function applyExtra() {
                            var lines = extraOptsEdit.text.split("\n");
                            var clean = [];
                            for (var i = 0; i < lines.length; ++i) {
                                var t = lines[i].trim();
                                if (t.length > 0) clean.push(t);
                            }
                            config.mpvExtraOptions = clean;
                        }
                        onActiveFocusChanged: if (activeFocus) root.ensureVis(applyOptsBtn)
                        Keys.onReturnPressed: applyExtra()
                        Text {
                            anchors.centerIn: parent
                            text: "Apply"
                            textFormat: Text.PlainText
                            color: theme.textPrimary
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: applyOptsBtn.applyExtra()
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: Math.max(72, extraOptsEdit.contentHeight + 18)
                    radius: 10
                    color: theme.surfaceElevated
                    border.color: extraOptsEdit.activeFocus ? "#FFFFFF" : theme.surfaceBorder
                    border.width: extraOptsEdit.activeFocus ? 2 : 1

                    TextEdit {
                        id: extraOptsEdit
                        anchors.fill: parent
                        anchors.margins: 10
                        color: theme.textPrimary
                        font.family: "monospace"
                        font.pixelSize: 12
                        wrapMode: TextEdit.Wrap
                        activeFocusOnTab: root.showAdvancedDiagnostics
                        text: config.mpvExtraOptions.join("\n")
                        Keys.onTabPressed: function(event) {
                            event.accepted = true;
                            var next = nextItemInFocusChain(true);
                            if (next) next.forceActiveFocus();
                        }
                        onActiveFocusChanged: if (activeFocus) root.ensureVis(extraOptsEdit)
                    }
                }

                ColumnLayout {
                    visible: Boolean(mpvController) && mpvController.configWarnings.length > 0
                    Layout.fillWidth: true
                    spacing: 4
                    Text {
                        text: "Config Warnings"
                        textFormat: Text.PlainText
                        color: "#F5B942"
                        font.pixelSize: 12
                        font.bold: true
                    }
                    Repeater {
                        model: mpvController ? mpvController.configWarnings : []
                        delegate: Text {
                            required property string modelData
                            Layout.fillWidth: true
                            text: "• " + modelData
                            textFormat: Text.PlainText
                            color: theme.textMuted
                            font.pixelSize: 11
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                ColumnLayout {
                    visible: Boolean(mpvController) && mpvController.loadedConfigFiles.length > 0
                    Layout.fillWidth: true
                    spacing: 3
                    Text {
                        text: "Loaded Config Files"
                        textFormat: Text.PlainText
                        color: theme.textSecondary
                        font.pixelSize: 12
                        font.bold: true
                    }
                    Repeater {
                        model: mpvController ? mpvController.loadedConfigFiles : []
                        delegate: Text {
                            required property string modelData
                            Layout.fillWidth: true
                            text: "• " + modelData
                            textFormat: Text.PlainText
                            color: theme.textMuted
                            font.pixelSize: 11
                            elide: Text.ElideMiddle
                        }
                    }
                }

                Rectangle {
                    visible: Boolean(mpvController)
                    implicitWidth: effLbl.implicitWidth + 22
                    height: 30
                    radius: 8
                    color: theme.surfaceElevated
                    border.color: theme.surfaceBorder
                    border.width: 1
                    Text {
                        id: effLbl
                        anchors.centerIn: parent
                        text: root.showEffectiveMpv ? "Hide Effective Options" : "Inspect Effective Options"
                        textFormat: Text.PlainText
                        color: theme.textSecondary
                        font.pixelSize: 11
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.showEffectiveMpv = !root.showEffectiveMpv
                    }
                }

                Rectangle {
                    visible: root.showEffectiveMpv && Boolean(mpvController)
                    Layout.fillWidth: true
                    implicitHeight: Math.min(200, effCol.implicitHeight + 16)
                    radius: 8
                    color: theme.surfaceMenu
                    border.color: theme.surfaceBorder
                    border.width: 1
                    Flickable {
                        anchors.fill: parent
                        anchors.margins: 8
                        contentHeight: effCol.implicitHeight
                        clip: true
                        ColumnLayout {
                            id: effCol
                            width: parent.width
                            spacing: 3
                            Repeater {
                                model: mpvController ? mpvController.effectiveConfigOptions : []
                                delegate: RowLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.key + " = " + modelData.value
                                        textFormat: Text.PlainText
                                        color: theme.textPrimary
                                        font.family: "monospace"
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        text: "[" + modelData.source + "]"
                                        textFormat: Text.PlainText
                                        color: theme.textMuted
                                        font.pixelSize: 10
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
