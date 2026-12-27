import QtQuick
import QtQuick.Layouts
import "../../components"

ColumnLayout {
    id: root
    required property var theme
    required property var config
    required property var authManager
    required property var appController
    property var ensureVisibleFn: null
    property bool showSwitchApiKey: false

    signal moveFocusToTopNav()

    function focusPrimary() {
        signOutBtn.forceActiveFocus();
    }

    function ensureVis(item) {
        if (ensureVisibleFn) ensureVisibleFn(item);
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

    spacing: 16

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: accCol.implicitHeight + 36
        radius: theme.radiusDialog
        color: theme.surfaceDialog
        border.color: theme.surfaceDialogBorder
        border.width: 1

        ColumnLayout {
            id: accCol
            anchors.fill: parent
            anchors.margins: 18
            spacing: 16

            RowLayout {
                Layout.fillWidth: true
                spacing: 14

                Rectangle {
                    width: 42
                    height: 42
                    radius: 21
                    color: theme.surfaceElevated
                    border.color: theme.surfaceBorder
                    border.width: 1
                    MaterialIcon {
                        anchors.centerIn: parent
                        icon: "person"
                        size: 20
                        color: theme.textPrimary
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3

                    Text {
                        Layout.fillWidth: true
                        text: authManager.username || "Signed-in User"
                        textFormat: Text.PlainText
                        color: theme.textPrimary
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(15)
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    Text {
                        Layout.fillWidth: true
                        text: authManager.authMethodName + " · " +
                              (authManager.ephemeralSessionWarning ? "Memory-only session" : "Credentials saved in keyring")
                        textFormat: Text.PlainText
                        color: theme.textMuted
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(12)
                        elide: Text.ElideRight
                    }
                }

                Rectangle {
                    id: signOutBtn
                    implicitWidth: signOutLbl.implicitWidth + 24
                    implicitHeight: 34
                    radius: 17
                    color: signOutHover.containsMouse ? theme.surfaceActiveRow : theme.surfaceElevated
                    border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorder
                    border.width: activeFocus ? 2 : 1
                    activeFocusOnTab: true
                    onActiveFocusChanged: if (activeFocus) root.ensureVis(signOutBtn)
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
                        font.pixelSize: theme.sp(12)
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

            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: "#1AFFFFFF"
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    text: "Relay Server URL"
                    textFormat: Text.PlainText
                    color: theme.textSecondary
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(12)
                    font.weight: Font.DemiBold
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
                            onActiveFocusChanged: if (activeFocus) root.ensureVis(srvEdit)
                            onEditingFinished: config.serverUrl = text
                        }
                    }

                    Rectangle {
                        id: switchKeyBtn
                        implicitWidth: switchKeyLbl.implicitWidth + 22
                        height: 38
                        radius: 10
                        color: root.showSwitchApiKey ? theme.surfaceActiveRow : theme.surfaceElevated
                        border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorder
                        border.width: activeFocus ? 2 : 1
                        activeFocusOnTab: true
                        onActiveFocusChanged: if (activeFocus) root.ensureVis(switchKeyBtn)
                        Keys.onReturnPressed: root.showSwitchApiKey = !root.showSwitchApiKey
                        Keys.onEnterPressed: root.showSwitchApiKey = !root.showSwitchApiKey
                        Keys.onSpacePressed: root.showSwitchApiKey = !root.showSwitchApiKey

                        Text {
                            id: switchKeyLbl
                            anchors.centerIn: parent
                            text: root.showSwitchApiKey ? "Hide API Key" : "Set API Key"
                            textFormat: Text.PlainText
                            color: theme.textSecondary
                            font.family: theme.fontFamilyBody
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
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(13)
                        clip: true
                        activeFocusOnTab: root.showSwitchApiKey
                        onActiveFocusChanged: if (activeFocus) root.ensureVis(newApiInput)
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
                    onActiveFocusChanged: if (activeFocus) root.ensureVis(applyKeyBtn)
                    function applyKey() { root.applyApiKey(); }
                    Keys.onReturnPressed: applyKey()
                    Keys.onEnterPressed: applyKey()
                    Keys.onSpacePressed: applyKey()

                    Text {
                        anchors.centerIn: parent
                        text: "Apply"
                        textFormat: Text.PlainText
                        color: theme.primaryCtaFg
                        font.family: theme.fontFamilyBody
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
}
