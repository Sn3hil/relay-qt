import QtQuick
import QtQuick.Layouts

Item {
    id: root
    required property var theme
    required property var authManager
    required property var config

    property bool showApiKeyForm: false
    property string urlErrorText: ""

    function focusPrimary() {
        oauthBtn.forceActiveFocus();
    }

    function commitServerUrl() {
        var trimmed = serverInput.text.trim();
        config.serverUrl = trimmed;
        var normTrimmed = trimmed.replace(/\/+$/, "");
        var normStored = (config.serverUrl || "").replace(/\/+$/, "");
        if (normTrimmed.length === 0 || normTrimmed.toLowerCase() !== normStored.toLowerCase()) {
            urlErrorText = "Enter a valid http:// or https:// server URL.";
            return false;
        }
        urlErrorText = "";
        return true;
    }

    Rectangle {
        anchors.fill: parent
        color: theme.bgCanvas

        Rectangle {
            width: parent.width * 0.9
            height: 460
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: -180
            radius: 300
            color: "#18FFFFFF"
            opacity: 0.25
        }
    }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, theme.sp(460))
        implicitHeight: authCol.implicitHeight + 56
        radius: theme.radiusDialog
        color: theme.surfaceDialog
        border.color: theme.surfaceDialogBorder
        border.width: 1

        ColumnLayout {
            id: authCol
            anchors.fill: parent
            anchors.margins: 28
            spacing: 18

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6

                Text {
                    text: "Relay"
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyHeading
                    font.pixelSize: theme.sp(32)
                    font.bold: true
                }

                Text {
                    Layout.fillWidth: true
                    text: "Sign in to browse your synced TorBox library and stream natively with libmpv."
                    textFormat: Text.PlainText
                    color: theme.textMuted
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(14)
                    wrapMode: Text.WordWrap
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6

                Text {
                    text: "Relay Server URL"
                    textFormat: Text.PlainText
                    color: theme.textSecondary
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(13)
                    font.weight: Font.DemiBold
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 44
                    radius: theme.radiusOption
                    color: theme.surfaceElevated
                    border.color: serverInput.activeFocus ? "#FFFFFF" : theme.surfaceBorder
                    border.width: serverInput.activeFocus ? 2 : 1

                    TextInput {
                        id: serverInput
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        verticalAlignment: TextInput.AlignVCenter
                        color: theme.textPrimary
                        selectionColor: "#4DFFFFFF"
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(14)
                        clip: true
                        activeFocusOnTab: true
                        text: config.serverUrl
                        onTextEdited: root.urlErrorText = ""
                        onEditingFinished: root.commitServerUrl()
                        Keys.onDownPressed: oauthBtn.forceActiveFocus()
                    }
                }

                Text {
                    visible: root.urlErrorText.length > 0
                    Layout.fillWidth: true
                    text: root.urlErrorText
                    textFormat: Text.PlainText
                    color: "#F06A78"
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(12)
                    wrapMode: Text.WordWrap
                }
            }

            Rectangle {
                id: oauthBtn
                Layout.fillWidth: true
                height: 46
                radius: theme.radiusPill
                color: oauthHover.containsMouse && !authManager.busy ? "#E8E8EE" : theme.primaryCtaBg
                border.color: oauthBtn.activeFocus ? "#99FFFFFF" : "transparent"
                border.width: oauthBtn.activeFocus ? 2 : 0
                opacity: authManager.busy ? 0.8 : 1.0
                activeFocusOnTab: true

                function activate() {
                    if (authManager.busy) {
                        authManager.cancelOAuthSignIn();
                    } else if (root.commitServerUrl()) {
                        authManager.startOAuthSignIn();
                    }
                }

                Keys.onUpPressed: serverInput.forceActiveFocus()
                Keys.onDownPressed: apiToggleText.forceActiveFocus()
                Keys.onReturnPressed: activate()
                Keys.onEnterPressed: activate()
                Keys.onSpacePressed: activate()

                Text {
                    anchors.centerIn: parent
                    text: authManager.busy ? "Waiting for Browser Sign-In..." : "Sign in with Browser (OAuth)"
                    textFormat: Text.PlainText
                    color: theme.primaryCtaFg
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(15)
                    font.bold: true
                }

                MouseArea {
                    id: oauthHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: oauthBtn.activate()
                }
            }

            Text {
                visible: authManager.busy
                Layout.alignment: Qt.AlignHCenter
                text: "Cancel OAuth sign-in"
                textFormat: Text.PlainText
                color: theme.textMuted
                font.family: theme.fontFamilyBody
                font.pixelSize: theme.sp(13)
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: authManager.cancelOAuthSignIn()
                }
            }

            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: theme.surfaceBorder
            }

            Text {
                id: apiToggleText
                Layout.alignment: Qt.AlignHCenter
                text: root.showApiKeyForm ? "Hide API Key sign-in" : "Or sign in with MCP API Key"
                textFormat: Text.PlainText
                color: activeFocus ? "#FFFFFF" : theme.textSecondary
                font.family: theme.fontFamilyBody
                font.pixelSize: theme.sp(13)
                font.weight: Font.DemiBold
                activeFocusOnTab: true
                Keys.onUpPressed: oauthBtn.forceActiveFocus()
                Keys.onDownPressed: if (root.showApiKeyForm) apiKeyInput.forceActiveFocus()
                Keys.onReturnPressed: {
                    root.showApiKeyForm = !root.showApiKeyForm;
                    if (root.showApiKeyForm) apiKeyInput.forceActiveFocus();
                }
                Keys.onSpacePressed: {
                    root.showApiKeyForm = !root.showApiKeyForm;
                    if (root.showApiKeyForm) apiKeyInput.forceActiveFocus();
                }

                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -4
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.showApiKeyForm = !root.showApiKeyForm
                }
            }

            ColumnLayout {
                visible: root.showApiKeyForm
                Layout.fillWidth: true
                spacing: 10

                Rectangle {
                    Layout.fillWidth: true
                    height: 44
                    radius: theme.radiusOption
                    color: theme.surfaceElevated
                    border.color: apiKeyInput.activeFocus ? "#FFFFFF" : theme.surfaceBorder
                    border.width: apiKeyInput.activeFocus ? 2 : 1

                    TextInput {
                        id: apiKeyInput
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        verticalAlignment: TextInput.AlignVCenter
                        color: theme.textPrimary
                        echoMode: TextInput.Password
                        selectionColor: "#4DFFFFFF"
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(14)
                        clip: true
                        activeFocusOnTab: root.showApiKeyForm
                        Keys.onUpPressed: apiToggleText.forceActiveFocus()
                        Keys.onDownPressed: verifyApiBtn.forceActiveFocus()
                        Keys.onReturnPressed: {
                            if (root.commitServerUrl()) authManager.signInWithApiKey(text);
                        }

                        Text {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: "<userId>:<hmac_sha256_hex>"
                            color: theme.textMuted
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(13)
                            visible: !apiKeyInput.text
                        }
                    }
                }

                Rectangle {
                    id: verifyApiBtn
                    Layout.fillWidth: true
                    height: 42
                    radius: theme.radiusOption
                    color: apiBtnHover.containsMouse ? theme.surfaceActiveRow : theme.surfaceElevated
                    border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorderStrong
                    border.width: activeFocus ? 2 : 1
                    activeFocusOnTab: root.showApiKeyForm
                    Keys.onUpPressed: apiKeyInput.forceActiveFocus()
                    Keys.onReturnPressed: {
                        if (root.commitServerUrl()) authManager.signInWithApiKey(apiKeyInput.text);
                    }
                    Keys.onSpacePressed: {
                        if (root.commitServerUrl()) authManager.signInWithApiKey(apiKeyInput.text);
                    }

                    Text {
                        anchors.centerIn: parent
                        text: "Verify & Sign In"
                        textFormat: Text.PlainText
                        color: theme.textPrimary
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(14)
                        font.weight: Font.DemiBold
                    }

                    MouseArea {
                        id: apiBtnHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (root.commitServerUrl()) authManager.signInWithApiKey(apiKeyInput.text);
                        }
                    }
                }
            }
        }
    }
}
