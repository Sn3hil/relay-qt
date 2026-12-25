import QtQuick
import QtQuick.Layouts
import Relay.Plugins 1.0

Item {
    id: root
    property var pluginApi: null
    property var theme: null

    readonly property color bgSurface: theme ? theme.surfaceDialog : "#141416"
    readonly property color bgElevated: theme ? theme.surfaceElevated : "#202023"
    readonly property color borderCol: theme ? theme.surfaceBorder : "#3A3A40"
    readonly property color textPrimary: theme ? theme.textPrimary : "#FFFFFF"
    readonly property color textMuted: theme ? theme.textMuted : "#ADADB5"
    readonly property color ctaBg: theme ? theme.primaryCtaBg : "#FFFFFF"
    readonly property color ctaFg: theme ? theme.primaryCtaFg : "#000000"

    SyncplayClient {
        id: client
        onSyncError: function(msg) {
            if (pluginApi) pluginApi.ui.showToast("Syncplay: " + msg, "error");
        }
    }

    Connections {
        target: pluginApi ? pluginApi.actions : null
        function onTriggered(actionId) {
            if (actionId === "toggle_syncplay" && pluginApi) {
                pluginApi.ui.toggleSidebar();
            }
        }
    }

    property bool _playerInitialized: false

    onPluginApiChanged: initializeFromApi()
    Component.onCompleted: initializeFromApi()

    function initializeFromApi() {
        if (!pluginApi || _playerInitialized) return;
        _playerInitialized = true;
        client.attachPlayer(pluginApi.player);
        roomInput.text = pluginApi.settings.get("room") || "";
        if (pluginApi.settings.get("autoConnect") === true) {
            connectWithSettings();
        }
    }

    Connections {
        target: pluginApi ? pluginApi.settings : null
        function onChanged(key, value) {
            if (key === "room" && !roomInput.activeFocus) {
                roomInput.text = value ? String(value) : "";
            }
        }
    }

    function connectWithSettings() {
        if (!pluginApi) return;
        var typedRoom = roomInput.text.trim();
        if (typedRoom.length > 0 && typedRoom !== (pluginApi.settings.get("room") || "")) {
            pluginApi.settings.set("room", typedRoom);
        }
        var host = pluginApi.settings.get("host") || "syncplay.pl";
        var port = Number(pluginApi.settings.get("port") || 8999);
        var tls = Boolean(pluginApi.settings.get("useTls"));
        var user = pluginApi.settings.get("username") || "relay-user";
        var room = typedRoom.length > 0 ? typedRoom : (pluginApi.settings.get("room") || "relay-room");
        var pass = pluginApi.settings.get("password") || "";
        client.connectToServer(host, port, tls, user, room, pass);
    }

    Rectangle {
        anchors.fill: parent
        color: root.bgSurface
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    text: "Syncplay"
                    textFormat: Text.PlainText
                    color: root.textPrimary
                    font.pixelSize: 18
                    font.bold: true
                }
                Text {
                    text: client.statusText
                    textFormat: Text.PlainText
                    color: client.connected ? "#57D996" : root.textMuted
                    font.pixelSize: 12
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }

            Rectangle {
                implicitWidth: connLbl.implicitWidth + 20
                height: 32
                radius: 16
                color: client.connected ? root.bgElevated : root.ctaBg
                border.color: client.connected ? root.borderCol : root.ctaBg
                border.width: 1

                Text {
                    id: connLbl
                    anchors.centerIn: parent
                    text: client.connected ? "Leave" : (client.connecting ? "..." : "Join")
                    textFormat: Text.PlainText
                    color: client.connected ? root.textPrimary : root.ctaFg
                    font.pixelSize: 12
                    font.bold: true
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (client.connected || client.connecting) {
                            client.disconnectFromServer();
                        } else {
                            root.connectWithSettings();
                        }
                    }
                }
            }
        }

        ColumnLayout {
            visible: !client.connected && !client.connecting
            Layout.fillWidth: true
            spacing: 6

            Rectangle {
                Layout.fillWidth: true
                height: 34
                radius: 8
                color: root.bgElevated
                border.color: root.borderCol
                border.width: 1
                clip: true
                TextInput {
                    id: roomInput
                    anchors.fill: parent
                    anchors.margins: 8
                    clip: true
                    verticalAlignment: TextInput.AlignVCenter
                    color: root.textPrimary
                    font.pixelSize: 12
                    onEditingFinished: if (pluginApi) pluginApi.settings.set("room", text.trim())
                    Text {
                        anchors.fill: parent
                        verticalAlignment: TextInput.AlignVCenter
                        text: "Room name"
                        color: root.textMuted
                        visible: !parent.text
                    }
                }
            }
        }

        Text {
            text: "Room (" + client.participants.length + ")"
            textFormat: Text.PlainText
            color: root.textMuted
            font.pixelSize: 12
            font.bold: true
        }

        ListView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(120, Math.max(36, count * 30))
            model: client.participants
            clip: true
            spacing: 4
            delegate: Rectangle {
                required property var modelData
                width: ListView.view.width
                height: 28
                radius: 6
                color: root.bgElevated
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    Text {
                        Layout.maximumWidth: parent.width * 0.55
                        text: modelData.username + (modelData.isSelf ? " (you)" : "")
                        textFormat: Text.PlainText
                        color: root.textPrimary
                        font.pixelSize: 12
                        font.bold: modelData.isSelf
                        elide: Text.ElideRight
                    }
                    Text {
                        Layout.fillWidth: true
                        text: modelData.filename || ""
                        textFormat: Text.PlainText
                        color: root.textMuted
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideMiddle
                    }
                }
            }
        }

        Text {
            text: "Room Chat"
            textFormat: Text.PlainText
            color: root.textMuted
            font.pixelSize: 12
            font.bold: true
        }

        ListView {
            id: chatList
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: client.chatMessages
            clip: true
            spacing: 6
            onCountChanged: Qt.callLater(positionViewAtEnd)

            delegate: ColumnLayout {
                required property var modelData
                width: ListView.view.width
                spacing: 1
                Text {
                    Layout.fillWidth: true
                    text: modelData.isSystem
                          ? ("[" + modelData.timestamp + "] " + modelData.message)
                          : (modelData.sender + " (" + modelData.timestamp + "): " + modelData.message)
                    textFormat: Text.PlainText
                    color: modelData.isSystem ? root.textMuted : root.textPrimary
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            height: 38
            radius: 10
            color: root.bgElevated
            border.color: chatInput.activeFocus ? "#66666E" : root.borderCol
            border.width: 1

            TextInput {
                id: chatInput
                anchors.fill: parent
                anchors.margins: 10
                clip: true
                verticalAlignment: TextInput.AlignVCenter
                color: root.textPrimary
                font.pixelSize: 13
                enabled: client.connected
                onAccepted: {
                    client.sendChat(text);
                    text = "";
                }
                Text {
                    anchors.fill: parent
                    verticalAlignment: TextInput.AlignVCenter
                    text: client.connected ? "Send chat message..." : "Join a room to chat"
                    color: root.textMuted
                    font.pixelSize: 12
                    visible: !parent.text
                }
            }
        }
    }
}
