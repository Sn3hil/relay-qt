import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import "../components"

Item {
    id: root
    required property var theme
    required property var config
    required property var authManager
    required property var appController
    required property var mpvController
    property var themeManager: null
    property var pluginManager: null
    property string expandedPluginId: ""
    property bool showEffectiveMpv: false
    property bool showSwitchApiKey: false

    signal moveFocusToTopNav()

    function focusPrimary() {
        scroller.contentY = 0;
        signOutBtn.forceActiveFocus();
    }

    function ensureVisible(item) {
        if (!item) return;
        var pos = item.mapToItem(settingsCol, 0, 0);
        var topY = Math.max(0, pos.y - 24);
        var bottomY = pos.y + item.height + 32;
        if (topY < scroller.contentY) {
            scroller.contentY = topY;
        } else if (bottomY > scroller.contentY + scroller.height) {
            var maxScroll = Math.max(0, scroller.contentHeight - scroller.height);
            scroller.contentY = Math.min(maxScroll, bottomY - scroller.height);
        }
    }

    Rectangle {
        anchors.fill: parent
        color: theme.bgCanvas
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

    function commitServerUrl() {
        var trimmed = srvEdit.text.trim();
        config.serverUrl = trimmed;
        var normTrimmed = trimmed.replace(/\/+$/, "");
        var normStored = (config.serverUrl || "").replace(/\/+$/, "");
        return normTrimmed.length > 0 && normTrimmed.toLowerCase() === normStored.toLowerCase();
    }

    function applyApiKey() {
        if (!root.commitServerUrl()) {
            appController.showToast("Enter a valid http:// or https:// server URL.", "error");
            return;
        }
        authManager.signInWithApiKey(newApiInput.text);
    }

    Connections {
        target: authManager
        function onSignInSucceeded() {
            if (root.showSwitchApiKey) {
                newApiInput.text = "";
                root.showSwitchApiKey = false;
            }
        }
    }

    Flickable {
        id: scroller
        anchors.fill: parent
        anchors.topMargin: Math.max(72, Math.max(36, theme.sp(42)) + (Qt.platform.os === "osx" && root.width < 660 ? 50 : 24))
        contentWidth: width
        contentHeight: settingsCol.implicitHeight + 64
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        ColumnLayout {
            id: settingsCol
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width - 64, theme.sp(820))
            spacing: 24

            Text {
                text: "Settings"
                textFormat: Text.PlainText
                color: theme.textPrimary
                font.family: theme.fontFamilyHeading
                font.pixelSize: theme.sp(28)
                font.bold: true
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: accCol.implicitHeight + 40
                radius: theme.radiusDialog
                color: theme.surfaceDialog
                border.color: theme.surfaceDialogBorder
                border.width: 1

                ColumnLayout {
                    id: accCol
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 14

                    Text {
                        text: "Relay Connection & Account"
                        textFormat: Text.PlainText
                        color: theme.textPrimary
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(18)
                        font.bold: true
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Text {
                                Layout.fillWidth: true
                                text: "Signed in as " + (authManager.username || "unknown") +
                                      " (" + authManager.authMethodName + ")"
                                textFormat: Text.PlainText
                                color: theme.textPrimary
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(14)
                                font.weight: Font.DemiBold
                                wrapMode: Text.WordWrap
                            }
                            Text {
                                Layout.fillWidth: true
                                text: config.serverUrl + " · Credentials: " +
                                      (authManager.ephemeralSessionWarning ? "Memory only (not persisted)" : "Saved")
                                textFormat: Text.PlainText
                                color: theme.textMuted
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(12)
                                wrapMode: Text.WordWrap
                            }
                        }

                        Rectangle {
                            id: signOutBtn
                            implicitWidth: signOutLbl.implicitWidth + 24
                            implicitHeight: Math.max(32, theme.sp(36))
                            radius: theme.radiusOption
                            color: signOutHover.containsMouse ? theme.surfaceActiveRow : theme.surfaceElevated
                            border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorder
                            border.width: activeFocus ? 2 : 1
                            activeFocusOnTab: true
                            onActiveFocusChanged: if (activeFocus) root.ensureVisible(signOutBtn)
                            Keys.onUpPressed: root.moveFocusToTopNav()
                            Keys.onReturnPressed: authManager.signOut()
                            Keys.onEnterPressed: authManager.signOut()
                            Keys.onSpacePressed: authManager.signOut()

                            Text {
                                id: signOutLbl
                                anchors.centerIn: parent
                                text: "Sign Out"
                                textFormat: Text.PlainText
                                color: theme.textPrimary
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(13)
                                font.weight: Font.DemiBold
                            }

                            MouseArea {
                                id: signOutHover
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: authManager.signOut()
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Rectangle {
                            Layout.fillWidth: true
                            height: 38
                            radius: 10
                            color: theme.surfaceElevated
                            border.color: srvEdit.activeFocus ? "#FFFFFF" : theme.surfaceBorder
                            border.width: srvEdit.activeFocus ? 2 : 1

                            TextInput {
                                id: srvEdit
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                verticalAlignment: TextInput.AlignVCenter
                                color: theme.textPrimary
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(13)
                                clip: true
                                activeFocusOnTab: true
                                text: config.serverUrl
                                onActiveFocusChanged: if (activeFocus) root.ensureVisible(srvEdit)
                                onEditingFinished: config.serverUrl = text
                            }
                        }

                        Rectangle {
                            id: switchKeyBtn
                            implicitWidth: switchKeyLbl.implicitWidth + 20
                            height: 38
                            radius: 10
                            color: theme.surfaceElevated
                            border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorder
                            border.width: activeFocus ? 2 : 1
                            activeFocusOnTab: true
                            onActiveFocusChanged: if (activeFocus) root.ensureVisible(switchKeyBtn)
                            Keys.onReturnPressed: root.showSwitchApiKey = !root.showSwitchApiKey
                            Keys.onEnterPressed: root.showSwitchApiKey = !root.showSwitchApiKey
                            Keys.onSpacePressed: root.showSwitchApiKey = !root.showSwitchApiKey
                            Text {
                                id: switchKeyLbl
                                anchors.centerIn: parent
                                text: root.showSwitchApiKey ? "Hide API Key" : "Set API Key"
                                textFormat: Text.PlainText
                                color: theme.textSecondary
                                font.pixelSize: theme.sp(12)
                                font.weight: Font.DemiBold
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.showSwitchApiKey = !root.showSwitchApiKey
                            }
                        }
                    }

                    RowLayout {
                        visible: root.showSwitchApiKey
                        Layout.fillWidth: true
                        spacing: 10

                        Rectangle {
                            Layout.fillWidth: true
                            height: 38
                            radius: 10
                            color: theme.surfaceElevated
                            border.color: newApiInput.activeFocus ? "#FFFFFF" : theme.surfaceBorder
                            border.width: newApiInput.activeFocus ? 2 : 1

                            TextInput {
                                id: newApiInput
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                verticalAlignment: TextInput.AlignVCenter
                                color: theme.textPrimary
                                echoMode: TextInput.Password
                                font.pixelSize: theme.sp(13)
                                clip: true
                                activeFocusOnTab: root.showSwitchApiKey
                                onActiveFocusChanged: if (activeFocus) root.ensureVisible(newApiInput)
                                Keys.onReturnPressed: root.applyApiKey()
                                Text {
                                    anchors.fill: parent
                                    verticalAlignment: TextInput.AlignVCenter
                                    text: "<userId>:<hmac_sha256_hex>"
                                    color: theme.textMuted
                                    visible: !newApiInput.text
                                }
                            }
                        }

                        Rectangle {
                            id: applyKeyBtn
                            implicitWidth: 96
                            height: 38
                            radius: 10
                            color: theme.primaryCtaBg
                            border.color: activeFocus ? "#99FFFFFF" : "transparent"
                            border.width: activeFocus ? 2 : 0
                            activeFocusOnTab: root.showSwitchApiKey
                            onActiveFocusChanged: if (activeFocus) root.ensureVisible(applyKeyBtn)
                            function applyKey() { root.applyApiKey(); }
                            Keys.onReturnPressed: applyKey()
                            Keys.onEnterPressed: applyKey()
                            Keys.onSpacePressed: applyKey()
                            Text {
                                anchors.centerIn: parent
                                text: "Apply Key"
                                textFormat: Text.PlainText
                                color: theme.primaryCtaFg
                                font.pixelSize: theme.sp(12)
                                font.bold: true
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: applyKeyBtn.applyKey()
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: mpvCol.implicitHeight + 40
                radius: theme.radiusDialog
                color: theme.surfaceDialog
                border.color: theme.surfaceDialogBorder
                border.width: 1

                ColumnLayout {
                    id: mpvCol
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 16

                    Text {
                        text: "Player & mpv Configuration"
                        textFormat: Text.PlainText
                        color: theme.textPrimary
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(18)
                        font.bold: true
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Repeater {
                            id: mpvModeRep
                            model: [
                                { id: 0, label: "Built-in Defaults" },
                                { id: 1, label: "Use ~/.config/mpv/" },
                                { id: 2, label: "Custom mpv.conf File" }
                            ]
                            delegate: Rectangle {
                                id: mpvModeBtn
                                required property int index
                                required property var modelData
                                readonly property bool active: config.mpvConfigMode === modelData.id
                                Layout.fillWidth: true
                                height: 40
                                radius: theme.radiusOption
                                color: active ? theme.primaryCtaBg : theme.surfaceElevated
                                border.color: mpvModeBtn.activeFocus ? "#FFFFFF" : (active ? theme.primaryCtaBg : theme.surfaceBorder)
                                border.width: mpvModeBtn.activeFocus ? 2 : 1
                                activeFocusOnTab: true
                                onActiveFocusChanged: if (activeFocus) root.ensureVisible(mpvModeBtn)
                                Keys.onLeftPressed: if (mpvModeBtn.index > 0) mpvModeRep.itemAt(mpvModeBtn.index - 1).forceActiveFocus()
                                Keys.onRightPressed: if (mpvModeBtn.index + 1 < mpvModeRep.count) mpvModeRep.itemAt(mpvModeBtn.index + 1).forceActiveFocus()
                                Keys.onReturnPressed: config.mpvConfigMode = mpvModeBtn.modelData.id
                                Keys.onEnterPressed: config.mpvConfigMode = mpvModeBtn.modelData.id
                                Keys.onSpacePressed: config.mpvConfigMode = mpvModeBtn.modelData.id

                                Text {
                                    anchors.fill: parent
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 6
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    text: modelData.label
                                    textFormat: Text.PlainText
                                    color: active ? theme.primaryCtaFg : theme.textPrimary
                                    font.family: theme.fontFamilyBody
                                    font.pixelSize: theme.sp(13)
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
                        spacing: 10

                        Rectangle {
                            Layout.fillWidth: true
                            height: 40
                            radius: theme.radiusOption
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
                                font.pixelSize: theme.sp(13)
                                elide: Text.ElideMiddle
                            }
                        }

                        Rectangle {
                            id: pickFileBtn
                            implicitWidth: 110
                            height: 40
                            radius: theme.radiusOption
                            color: pickHover.containsMouse ? theme.surfaceActiveRow : theme.surfaceElevated
                            border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorderStrong
                            border.width: activeFocus ? 2 : 1
                            activeFocusOnTab: config.mpvConfigMode === 2
                            onActiveFocusChanged: if (activeFocus) root.ensureVisible(pickFileBtn)
                            Keys.onReturnPressed: mpvConfPicker.open()
                            Keys.onEnterPressed: mpvConfPicker.open()
                            Keys.onSpacePressed: mpvConfPicker.open()

                            Text {
                                anchors.centerIn: parent
                                text: "Pick File..."
                                textFormat: Text.PlainText
                                color: theme.textPrimary
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(13)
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

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            Text {
                                text: "Hardware Decoding (hwdec)"
                                textFormat: Text.PlainText
                                color: theme.textSecondary
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(12)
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
                                        implicitWidth: hwLbl.implicitWidth + 16
                                        height: 32
                                        radius: 8
                                        color: active ? theme.surfaceActiveRow : theme.surfaceElevated
                                        border.color: hwBtn.activeFocus ? "#FFFFFF" : (active ? theme.textPrimary : theme.surfaceBorder)
                                        border.width: hwBtn.activeFocus ? 2 : 1
                                        activeFocusOnTab: true
                                        onActiveFocusChanged: if (activeFocus) root.ensureVisible(hwBtn)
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
                    }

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
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                height: 38
                                radius: 10
                                color: theme.surfaceElevated
                                border.color: slangInput.activeFocus ? "#FFFFFF" : theme.surfaceBorder
                                border.width: slangInput.activeFocus ? 2 : 1
                                TextInput {
                                    id: slangInput
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    verticalAlignment: TextInput.AlignVCenter
                                    color: theme.textPrimary
                                    font.family: theme.fontFamilyBody
                                    font.pixelSize: theme.sp(13)
                                    activeFocusOnTab: true
                                    text: config.mpvSubLang
                                    onActiveFocusChanged: if (activeFocus) root.ensureVisible(slangInput)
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
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                height: 38
                                radius: 10
                                color: theme.surfaceElevated
                                border.color: alangInput.activeFocus ? "#FFFFFF" : theme.surfaceBorder
                                border.width: alangInput.activeFocus ? 2 : 1
                                TextInput {
                                    id: alangInput
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    verticalAlignment: TextInput.AlignVCenter
                                    color: theme.textPrimary
                                    font.family: theme.fontFamilyBody
                                    font.pixelSize: theme.sp(13)
                                    activeFocusOnTab: true
                                    text: config.mpvAudioLang
                                    onActiveFocusChanged: if (activeFocus) root.ensureVisible(alangInput)
                                    onEditingFinished: config.mpvAudioLang = text
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 16

                        Text {
                            text: "Default Volume: " + config.mpvVolume + "%"
                            textFormat: Text.PlainText
                            color: theme.textSecondary
                            font.pixelSize: theme.sp(12)
                        }

                        Item {
                            id: volSlider
                            Layout.fillWidth: true
                            height: 24
                            activeFocusOnTab: true
                            onActiveFocusChanged: if (activeFocus) root.ensureVisible(volSlider)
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
                            onActiveFocusChanged: if (activeFocus) root.ensureVisible(muteBtn)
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

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: "Extra mpv Options (one key=value per line)"
                                textFormat: Text.PlainText
                                color: theme.textSecondary
                                font.pixelSize: theme.sp(12)
                            }
                            Rectangle {
                                id: applyOptsBtn
                                implicitWidth: 112; height: 28; radius: 8
                                color: theme.surfaceElevated
                                border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorder
                                border.width: activeFocus ? 2 : 1
                                activeFocusOnTab: true
                                function applyExtra() {
                                    var lines = extraOptsEdit.text.split("\n");
                                    var clean = [];
                                    for (var i = 0; i < lines.length; ++i) {
                                        var t = lines[i].trim();
                                        if (t.length > 0) clean.push(t);
                                    }
                                    config.mpvExtraOptions = clean;
                                }
                                onActiveFocusChanged: if (activeFocus) root.ensureVisible(applyOptsBtn)
                                Keys.onReturnPressed: applyExtra()
                                Keys.onEnterPressed: applyExtra()
                                Keys.onSpacePressed: applyExtra()
                                Text {
                                    anchors.centerIn: parent
                                    text: "Apply Options"
                                    textFormat: Text.PlainText
                                    color: theme.textPrimary
                                    font.pixelSize: theme.sp(11)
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
                            implicitHeight: Math.max(76, extraOptsEdit.contentHeight + 20)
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
                                font.pixelSize: theme.sp(12)
                                wrapMode: TextEdit.Wrap
                                activeFocusOnTab: true
                                text: config.mpvExtraOptions.join("\n")
                                Keys.onTabPressed: function(event) {
                                    event.accepted = true;
                                    var next = nextItemInFocusChain(true);
                                    if (next) next.forceActiveFocus();
                                }
                                Keys.onBacktabPressed: function(event) {
                                    event.accepted = true;
                                    var prev = nextItemInFocusChain(false);
                                    if (prev) prev.forceActiveFocus();
                                }
                                onActiveFocusChanged: if (activeFocus) root.ensureVisible(extraOptsEdit)
                            }
                        }
                    }

                    ColumnLayout {
                        visible: Boolean(mpvController) && mpvController.loadedConfigFiles.length > 0
                        Layout.fillWidth: true
                        spacing: 4

                        Text {
                            text: "Active mpv Files & Scripts"
                            textFormat: Text.PlainText
                            color: theme.textSecondary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(12)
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
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(12)
                                elide: Text.ElideMiddle
                            }
                        }
                    }

                    ColumnLayout {
                        visible: Boolean(mpvController) && mpvController.configWarnings.length > 0
                        Layout.fillWidth: true
                        spacing: 4

                        Text {
                            text: "mpv Config Warnings"
                            textFormat: Text.PlainText
                            color: "#F5B942"
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(12)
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
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(12)
                                wrapMode: Text.WordWrap
                            }
                        }
                    }

                    Rectangle {
                        id: inspectEffBtn
                        visible: Boolean(mpvController)
                        implicitWidth: effBtnLbl.implicitWidth + 24
                        height: 32
                        radius: 10
                        color: theme.surfaceElevated
                        border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorder
                        border.width: activeFocus ? 2 : 1
                        activeFocusOnTab: Boolean(mpvController)
                        onActiveFocusChanged: if (activeFocus) root.ensureVisible(inspectEffBtn)
                        Keys.onReturnPressed: root.showEffectiveMpv = !root.showEffectiveMpv
                        Keys.onEnterPressed: root.showEffectiveMpv = !root.showEffectiveMpv
                        Keys.onSpacePressed: root.showEffectiveMpv = !root.showEffectiveMpv
                        Text {
                            id: effBtnLbl
                            anchors.centerIn: parent
                            text: root.showEffectiveMpv ? "Hide Effective mpv Config" : "Inspect Effective mpv Config"
                            textFormat: Text.PlainText
                            color: theme.textSecondary
                            font.pixelSize: theme.sp(12)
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
                        implicitHeight: Math.min(220, effListCol.implicitHeight + 20)
                        radius: 10
                        color: theme.surfaceMenu
                        border.color: theme.surfaceBorder
                        border.width: 1

                        Flickable {
                            anchors.fill: parent
                            anchors.margins: 10
                            contentHeight: effListCol.implicitHeight
                            clip: true

                            ColumnLayout {
                                id: effListCol
                                width: parent.width
                                spacing: 4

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
                                            font.pixelSize: 11
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: scaleCol.implicitHeight + 40
                radius: theme.radiusDialog
                color: theme.surfaceDialog
                border.color: theme.surfaceDialogBorder
                border.width: 1

                ColumnLayout {
                    id: scaleCol
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 14

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        MaterialIcon {
                            icon: "display_settings"
                            size: 20
                            scaleFactor: theme.uiScale
                            color: theme.textPrimary
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                text: "Interface Size"
                                textFormat: Text.PlainText
                                color: theme.textPrimary
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(18)
                                font.bold: true
                            }
                            Text {
                                text: "Shortcut: Ctrl + Mouse Wheel or Ctrl + '+' / '-'"
                                textFormat: Text.PlainText
                                color: theme.textMuted
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(11)
                            }
                        }

                        Text {
                            text: Math.round(config.uiScale * 100) + "%"
                            textFormat: Text.PlainText
                            color: theme.textSecondary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(14)
                            font.weight: Font.DemiBold
                        }

                        Rectangle {
                            id: resetScaleBtn
                            visible: Math.abs(config.uiScale - 1.0) > 0.01
                            implicitWidth: resetScaleLbl.implicitWidth + 18
                            height: 28
                            radius: 14
                            color: resetScaleHover.containsMouse ? theme.surfaceActiveRow : theme.surfaceElevated
                            border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorder
                            border.width: activeFocus ? 2 : 1
                            activeFocusOnTab: visible
                            onActiveFocusChanged: if (activeFocus) root.ensureVisible(resetScaleBtn)
                            Keys.onReturnPressed: config.uiScale = 1.0
                            Keys.onEnterPressed: config.uiScale = 1.0
                            Keys.onSpacePressed: config.uiScale = 1.0

                            Text {
                                id: resetScaleLbl
                                anchors.centerIn: parent
                                text: "Reset"
                                textFormat: Text.PlainText
                                color: theme.textSecondary
                                font.pixelSize: theme.sp(12)
                            }
                            MouseArea {
                                id: resetScaleHover
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: config.uiScale = 1.0
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Repeater {
                            id: scalePresetRep
                            model: [
                                { label: "Compact (85%)", val: 0.85 },
                                { label: "Default (100%)", val: 1.0 },
                                { label: "Comfortable (115%)", val: 1.15 },
                                { label: "Large (130%)", val: 1.30 }
                            ]
                            delegate: Rectangle {
                                id: scalePresetBtn
                                required property int index
                                required property var modelData
                                readonly property bool active: Math.abs(config.uiScale - modelData.val) < 0.02
                                Layout.fillWidth: true
                                height: 34
                                radius: theme.radiusOption
                                color: active ? theme.primaryCtaBg : theme.surfaceElevated
                                border.color: scalePresetBtn.activeFocus ? "#FFFFFF" : (active ? theme.primaryCtaBg : theme.surfaceBorder)
                                border.width: scalePresetBtn.activeFocus ? 2 : 1
                                activeFocusOnTab: true
                                onActiveFocusChanged: if (activeFocus) root.ensureVisible(scalePresetBtn)
                                Keys.onLeftPressed: if (scalePresetBtn.index > 0) scalePresetRep.itemAt(scalePresetBtn.index - 1).forceActiveFocus()
                                Keys.onRightPressed: if (scalePresetBtn.index + 1 < scalePresetRep.count) scalePresetRep.itemAt(scalePresetBtn.index + 1).forceActiveFocus()
                                Keys.onReturnPressed: config.uiScale = scalePresetBtn.modelData.val
                                Keys.onEnterPressed: config.uiScale = scalePresetBtn.modelData.val
                                Keys.onSpacePressed: config.uiScale = scalePresetBtn.modelData.val

                                Behavior on color { ColorAnimation { duration: theme.animFast } }

                                Text {
                                    anchors.fill: parent
                                    anchors.leftMargin: 4
                                    anchors.rightMargin: 4
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    text: modelData.label
                                    textFormat: Text.PlainText
                                    color: active ? theme.primaryCtaFg : theme.textSecondary
                                    font.family: theme.fontFamilyBody
                                    font.pixelSize: theme.sp(12)
                                    font.weight: active ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: config.uiScale = scalePresetBtn.modelData.val
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Text {
                            text: "75%"
                            textFormat: Text.PlainText
                            color: theme.textMuted
                            font.pixelSize: theme.sp(12)
                        }

                        Item {
                            id: uiScaleSlider
                            Layout.fillWidth: true
                            height: 24
                            activeFocusOnTab: true
                            onActiveFocusChanged: if (activeFocus) root.ensureVisible(uiScaleSlider)
                            Keys.onLeftPressed: appController.adjustUiScale(-0.05)
                            Keys.onRightPressed: appController.adjustUiScale(0.05)

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width
                                height: 5
                                radius: 2.5
                                color: theme.surfaceElevated
                                border.color: uiScaleSlider.activeFocus ? "#FFFFFF" : "transparent"
                                border.width: uiScaleSlider.activeFocus ? 1 : 0

                                Rectangle {
                                    height: parent.height
                                    width: parent.width * Math.max(0.0, Math.min(1.0, (config.uiScale - 0.75) / 0.75))
                                    radius: 2.5
                                    color: theme.accent
                                }
                            }

                            Rectangle {
                                width: 14
                                height: 14
                                radius: 7
                                anchors.verticalCenter: parent.verticalCenter
                                x: Math.max(0, Math.min(parent.width - width,
                                    parent.width * ((config.uiScale - 0.75) / 0.75) - width / 2))
                                color: theme.primaryCtaBg
                                border.color: uiScaleSlider.activeFocus ? "#FFFFFF" : "transparent"
                                border.width: uiScaleSlider.activeFocus ? 2 : 0
                            }

                            MouseArea {
                                anchors.fill: parent
                                preventStealing: true
                                cursorShape: Qt.PointingHandCursor
                                onPressed: function(m) {
                                    var raw = 0.75 + (m.x / Math.max(1, width)) * 0.75;
                                    config.uiScale = Math.round(Math.max(0.75, Math.min(1.50, raw)) * 20) / 20.0;
                                }
                                onPositionChanged: function(m) {
                                    if (pressed) {
                                        var raw = 0.75 + (m.x / Math.max(1, width)) * 0.75;
                                        config.uiScale = Math.round(Math.max(0.75, Math.min(1.50, raw)) * 20) / 20.0;
                                    }
                                }
                            }
                        }

                        Text {
                            text: "150%"
                            textFormat: Text.PlainText
                            color: theme.textMuted
                            font.pixelSize: theme.sp(12)
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: themesCol.implicitHeight + 40
                radius: theme.radiusDialog
                color: theme.surfaceDialog
                border.color: theme.surfaceDialogBorder
                border.width: 1

                ColumnLayout {
                    id: themesCol
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 14

                    Text {
                        text: "Themes"
                        textFormat: Text.PlainText
                        color: theme.textPrimary
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(18)
                        font.bold: true
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 12

                        Repeater {
                            model: themeManager ? themeManager.availableThemes : []
                            delegate: Rectangle {
                                id: themeCard
                                required property var modelData
                                readonly property bool selected: themeManager && themeManager.activeThemeId === modelData.id
                                width: Math.max(210, theme.sp(248))
                                implicitHeight: thCol.implicitHeight + 24
                                radius: theme.radiusOption
                                color: selected ? theme.surfaceActiveRow : theme.surfaceElevated
                                border.color: themeCard.activeFocus ? "#FFFFFF" : (selected ? theme.accent : theme.surfaceBorder)
                                border.width: themeCard.activeFocus || selected ? 2 : 1
                                activeFocusOnTab: true
                                onActiveFocusChanged: if (activeFocus) root.ensureVisible(themeCard)
                                Keys.onReturnPressed: if (themeManager) themeManager.selectTheme(themeCard.modelData.id)
                                Keys.onEnterPressed: if (themeManager) themeManager.selectTheme(themeCard.modelData.id)
                                Keys.onSpacePressed: if (themeManager) themeManager.selectTheme(themeCard.modelData.id)

                                ColumnLayout {
                                    id: thCol
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 6

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 8

                                        Row {
                                            spacing: 3
                                            Rectangle { width: 12; height: 12; radius: 6; color: modelData.previewBg; border.color: "#44FFFFFF"; border.width: 1 }
                                            Rectangle { width: 12; height: 12; radius: 6; color: modelData.previewSurface; border.color: "#44FFFFFF"; border.width: 1 }
                                            Rectangle { width: 12; height: 12; radius: 6; color: modelData.previewAccent }
                                        }

                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.name
                                            textFormat: Text.PlainText
                                            color: theme.textPrimary
                                            font.family: theme.fontFamilyBody
                                            font.pixelSize: theme.sp(14)
                                            font.bold: true
                                            elide: Text.ElideRight
                                        }

                                        Rectangle {
                                            visible: Boolean(modelData.hasCustomOsd)
                                            implicitWidth: osdBadgeLbl.implicitWidth + 10
                                            height: 18
                                            radius: 9
                                            color: theme.surfaceMenu
                                            border.color: theme.surfaceBorder
                                            border.width: 1
                                            Text {
                                                id: osdBadgeLbl
                                                anchors.centerIn: parent
                                                text: "OSD"
                                                textFormat: Text.PlainText
                                                color: theme.textSecondary
                                                font.pixelSize: 10
                                            }
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.description || ("By " + modelData.author)
                                        textFormat: Text.PlainText
                                        color: theme.textMuted
                                        font.family: theme.fontFamilyBody
                                        font.pixelSize: theme.sp(12)
                                        wrapMode: Text.WordWrap
                                        maximumLineCount: 2
                                        elide: Text.ElideRight
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: if (themeManager) themeManager.selectTheme(themeCard.modelData.id)
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: pluginsCol.implicitHeight + 40
                radius: theme.radiusDialog
                color: theme.surfaceDialog
                border.color: theme.surfaceDialogBorder
                border.width: 1

                ColumnLayout {
                    id: pluginsCol
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 14

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                text: "Plugins"
                                textFormat: Text.PlainText
                                color: theme.textPrimary
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(18)
                                font.bold: true
                            }
                            Text {
                                text: pluginManager ? ("User plugins: " + pluginManager.userPluginsDir) : ""
                                textFormat: Text.PlainText
                                color: theme.textMuted
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(11)
                                elide: Text.ElideMiddle
                                Layout.fillWidth: true
                            }
                        }

                        Rectangle {
                            id: openDirBtn
                            implicitWidth: openDirLbl.implicitWidth + 20
                            height: 34
                            radius: 10
                            color: theme.surfaceElevated
                            border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorder
                            border.width: activeFocus ? 2 : 1
                            activeFocusOnTab: true
                            onActiveFocusChanged: if (activeFocus) root.ensureVisible(openDirBtn)
                            Keys.onReturnPressed: if (pluginManager) pluginManager.openUserPluginsDir()
                            Keys.onEnterPressed: if (pluginManager) pluginManager.openUserPluginsDir()
                            Keys.onSpacePressed: if (pluginManager) pluginManager.openUserPluginsDir()
                            Text {
                                id: openDirLbl
                                anchors.centerIn: parent
                                text: "Open Folder"
                                textFormat: Text.PlainText
                                color: theme.textPrimary
                                font.pixelSize: theme.sp(12)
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
                            implicitWidth: reloadLbl.implicitWidth + 20
                            height: 34
                            radius: 10
                            color: theme.surfaceElevated
                            border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorder
                            border.width: activeFocus ? 2 : 1
                            activeFocusOnTab: true
                            onActiveFocusChanged: if (activeFocus) root.ensureVisible(reloadPlugBtn)
                            Keys.onReturnPressed: if (pluginManager) pluginManager.reloadPlugins()
                            Keys.onEnterPressed: if (pluginManager) pluginManager.reloadPlugins()
                            Keys.onSpacePressed: if (pluginManager) pluginManager.reloadPlugins()
                            Text {
                                id: reloadLbl
                                anchors.centerIn: parent
                                text: "Reload"
                                textFormat: Text.PlainText
                                color: theme.textPrimary
                                font.pixelSize: theme.sp(12)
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
                            MaterialIcon {
                                icon: "warning"
                                size: 15
                                color: "#F5B942"
                            }
                            Text {
                                Layout.fillWidth: true
                                text: modelData
                                textFormat: Text.PlainText
                                color: "#F5B942"
                                font.pixelSize: theme.sp(12)
                                wrapMode: Text.WordWrap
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
                            readonly property var bridge: pluginManager ? pluginManager.bridgeForPlugin(modelData.id) : null

                            Layout.fillWidth: true
                            implicitHeight: pCardCol.implicitHeight + 28
                            radius: theme.radiusOption
                            color: theme.surfaceElevated
                            border.color: expanded ? theme.surfaceBorderStrong : theme.surfaceBorder
                            border.width: 1

                            ColumnLayout {
                                id: pCardCol
                                anchors.fill: parent
                                anchors.margins: 14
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
                                                font.pixelSize: theme.sp(15)
                                                font.bold: true
                                            }
                                            Text {
                                                text: "v" + modelData.version + (modelData.isBuiltin ? " · Built-in" : "")
                                                textFormat: Text.PlainText
                                                color: theme.textMuted
                                                font.pixelSize: theme.sp(11)
                                            }
                                        }

                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.description
                                            textFormat: Text.PlainText
                                            color: theme.textSecondary
                                            font.pixelSize: theme.sp(12)
                                            wrapMode: Text.WordWrap
                                        }

                                        Text {
                                            visible: modelData.permissions && modelData.permissions.length > 0
                                            Layout.fillWidth: true
                                            text: "Permissions: " + (modelData.permissions ? modelData.permissions.join(", ") : "")
                                            textFormat: Text.PlainText
                                            color: theme.textMuted
                                            font.pixelSize: theme.sp(11)
                                            wrapMode: Text.WordWrap
                                        }
                                    }

                                    Rectangle {
                                        id: cfgBtn
                                        visible: modelData.hasSettings
                                        implicitWidth: cfgBtnLbl.implicitWidth + 20
                                        height: 30
                                        radius: 15
                                        color: expanded ? theme.primaryCtaBg : theme.surfaceMenu
                                        border.color: activeFocus ? "#FFFFFF" : (expanded ? theme.primaryCtaBg : theme.surfaceBorder)
                                        border.width: activeFocus ? 2 : 1
                                        activeFocusOnTab: visible
                                        onActiveFocusChanged: if (activeFocus) root.ensureVisible(cfgBtn)
                                        Keys.onReturnPressed: root.expandedPluginId = expanded ? "" : modelData.id
                                        Keys.onEnterPressed: root.expandedPluginId = expanded ? "" : modelData.id
                                        Keys.onSpacePressed: root.expandedPluginId = expanded ? "" : modelData.id

                                        Text {
                                            id: cfgBtnLbl
                                            anchors.centerIn: parent
                                            text: expanded ? "Hide Settings" : "Settings"
                                            textFormat: Text.PlainText
                                            color: expanded ? theme.primaryCtaFg : theme.textPrimary
                                            font.pixelSize: theme.sp(12)
                                            font.weight: Font.DemiBold
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: root.expandedPluginId = expanded ? "" : modelData.id
                                        }
                                    }

                                    Rectangle {
                                        id: toggleBtn
                                        width: 44
                                        height: 24
                                        radius: 12
                                        color: modelData.enabled ? theme.primaryCtaBg : theme.surfaceMenu
                                        border.color: activeFocus ? "#FFFFFF" : (modelData.enabled ? theme.primaryCtaBg : theme.surfaceBorder)
                                        border.width: activeFocus ? 2 : 1
                                        activeFocusOnTab: true
                                        onActiveFocusChanged: if (activeFocus) root.ensureVisible(toggleBtn)
                                        Keys.onReturnPressed: pluginManager.setPluginEnabled(modelData.id, !modelData.enabled)
                                        Keys.onEnterPressed: pluginManager.setPluginEnabled(modelData.id, !modelData.enabled)
                                        Keys.onSpacePressed: pluginManager.setPluginEnabled(modelData.id, !modelData.enabled)

                                        Rectangle {
                                            width: 18; height: 18; radius: 9
                                            anchors.verticalCenter: parent.verticalCenter
                                            x: modelData.enabled ? 23 : 3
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
                                    color: theme.surfaceBorder
                                }

                                Loader {
                                    visible: expanded && Boolean(modelData.settingsQmlUrl)
                                    active: expanded && Boolean(modelData.settingsQmlUrl)
                                    Layout.fillWidth: true
                                    Component.onCompleted: {
                                        if (active) {
                                            setSource(modelData.settingsQmlUrl, { pluginApi: bridge });
                                        }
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
            }
        }
    }
}
