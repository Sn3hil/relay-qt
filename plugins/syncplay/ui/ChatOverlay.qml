import QtQuick
import QtQuick.Layouts
import QtQuick.Window

Item {
    id: root
    objectName: "syncplayOverlayRoot"
    property var pluginApi: null
    property var theme: null

    readonly property var client: (pluginApi && pluginApi.syncplay) ? pluginApi.syncplay : null
    readonly property bool isConnected: Boolean(client && client.connected)
    readonly property bool macTitlebarOverlay: Qt.platform.os === "osx" &&
                                               Window.window !== null &&
                                               Window.window.visibility !== Window.FullScreen

    readonly property color textPrimary: theme ? theme.osdText : "#FFFFFF"
    readonly property color textMuted: theme ? theme.textMuted : "#C8C8D0"
    readonly property string fontBody: theme ? theme.fontFamilyBody : "sans-serif"
    readonly property int maxVisibleMessages: 8
    property int messageLifetimeMs: 5000

    property int fontSizePx: 14
    property bool overlayEnabled: true
    property int bgOpacityPct: 0
    readonly property real bgOpacity: bgOpacityPct / 100.0
    property bool quickChatOpen: false
    property int _nextMsgId: 1

    signal releaseFocusRequested()

    Component.onCompleted: syncSettings()
    onPluginApiChanged: syncSettings()

    onVisibleChanged: {
        if (!visible) {
            closeQuickChat();
        }
    }

    function clampInt(val, minV, maxV, fallbackV) {
        var n = Number(val);
        if (isNaN(n)) return fallbackV;
        return Math.max(minV, Math.min(maxV, Math.round(n)));
    }

    function syncSettings() {
        if (!pluginApi) return;
        fontSizePx = clampInt(pluginApi.settings.get("chatOverlayFontSize"), 10, 28, 14);
        var enabledVal = pluginApi.settings.get("chatOverlayEnabled");
        overlayEnabled = (enabledVal === undefined || enabledVal === null) ? true : Boolean(enabledVal);
        bgOpacityPct = clampInt(pluginApi.settings.get("chatOverlayOpacity"), 0, 100, 0);
        if (!overlayEnabled) {
            clearOverlayBuffer();
            closeQuickChat();
        }
    }

    function clearOverlayBuffer() {
        expireTimer.stop();
        overlayMessages.clear();
    }

    function pushOverlayMessage(sender, message, timestamp, isSystem) {
        if (!overlayEnabled || !message || message.length === 0) return;
        overlayMessages.append({
            msgId: _nextMsgId++,
            sender: sender || "",
            message: message,
            timestamp: timestamp || "",
            isSystem: Boolean(isSystem)
        });
        while (overlayMessages.count > maxVisibleMessages) {
            overlayMessages.remove(0);
        }
        if (!quickChatOpen) {
            expireTimer.restart();
        }
    }

    function openQuickChat() {
        if (!isConnected || !overlayEnabled) return false;
        if (quickChatOpen) {
            quickChatInput.forceActiveFocus();
            return true;
        }
        expireTimer.stop();
        quickChatOpen = true;
        quickChatInput.text = "";
        Qt.callLater(function() {
            if (root.quickChatOpen) {
                quickChatInput.forceActiveFocus();
            }
        });
        return true;
    }

    function closeQuickChat() {
        if (!quickChatOpen) return;
        quickChatOpen = false;
        quickChatInput.text = "";
        if (overlayEnabled && overlayMessages.count > 0) {
            expireTimer.restart();
        }
        releaseFocusRequested();
    }

    function submitQuickChat() {
        var msg = quickChatInput.text.trim();
        if (msg.length > 0 && client && isConnected) {
            client.sendChat(msg);
        }
        closeQuickChat();
    }

    ListModel {
        id: overlayMessages
    }

    // Clears the whole active buffer only after inactivity so continuous chat
    // stays visible together, then starts fresh once cleared.
    Timer {
        id: expireTimer
        interval: root.messageLifetimeMs
        repeat: false
        running: false
        onTriggered: {
            if (!root.quickChatOpen) {
                overlayMessages.clear();
            }
        }
    }

    Connections {
        target: pluginApi ? pluginApi.actions : null
        ignoreUnknownSignals: true
        function onTriggered(actionId) {
            if (actionId === "open_quick_chat") {
                root.openQuickChat();
            }
        }
    }

    Connections {
        target: pluginApi ? pluginApi.settings : null
        ignoreUnknownSignals: true
        function onChanged(key) {
            if (key === "chatOverlayEnabled" || key === "chatOverlayOpacity" || key === "chatOverlayFontSize") {
                root.syncSettings();
            }
        }
    }

    Connections {
        target: root.client
        ignoreUnknownSignals: true
        function onChatMessageAdded(sender, message, timestamp, isSystem) {
            root.pushOverlayMessage(sender, message, timestamp, isSystem);
        }
        function onConnectionChanged() {
            if (!root.isConnected) {
                root.clearOverlayBuffer();
                if (root.quickChatOpen) {
                    root.closeQuickChat();
                }
            }
        }
    }

    Rectangle {
        id: overlaySurface
        objectName: "syncplayOverlaySurface"
        readonly property bool hasBg: root.bgOpacity > 0.005
        readonly property int padX: hasBg ? 10 : 0
        readonly property int padY: hasBg ? 7 : 0
        visible: root.overlayEnabled && (overlayMessages.count > 0 || root.quickChatOpen)
        anchors.left: parent.left
        anchors.leftMargin: 20
        anchors.top: parent.top
        anchors.topMargin: root.macTitlebarOverlay ? 96 : 74
        width: Math.max(240, Math.min(460, root.width * 0.40))
        height: surfaceCol.implicitHeight + padY * 2
        radius: hasBg ? 8 : 0
        color: hasBg ? Qt.rgba(0.05, 0.05, 0.06, root.bgOpacity) : "transparent"

        Column {
            id: surfaceCol
            x: overlaySurface.padX
            y: overlaySurface.padY
            width: overlaySurface.width - overlaySurface.padX * 2
            spacing: 4

            ListView {
                id: toastList
                objectName: "syncplayOverlayToasts"
                visible: overlayMessages.count > 0
                width: parent.width
                height: visible ? contentHeight : 0
                interactive: false
                spacing: 3
                model: overlayMessages

                add: Transition {
                    NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 140 }
                }
                remove: Transition {
                    NumberAnimation { property: "opacity"; to: 0.0; duration: 220 }
                }
                displaced: Transition {
                    NumberAnimation { property: "y"; duration: 140; easing.type: Easing.OutCubic }
                }

                delegate: Text {
                    required property string sender
                    required property string message
                    required property string timestamp
                    required property bool isSystem

                    width: toastList.width
                    text: isSystem ? message : (sender + ": " + message)
                    textFormat: Text.PlainText
                    color: isSystem ? root.textMuted : root.textPrimary
                    font.family: root.fontBody
                    font.pixelSize: isSystem ? Math.max(10, root.fontSizePx - 1) : root.fontSizePx
                    font.weight: isSystem ? Font.Normal : Font.Medium
                    font.italic: isSystem
                    style: root.bgOpacity < 0.35 ? Text.Outline : Text.Normal
                    styleColor: "#CC000000"
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                }
            }

            Item {
                id: composerContainer
                visible: root.quickChatOpen
                width: parent.width
                height: visible ? composerRow.implicitHeight : 0

                // Keep focus on quick chat when clicking the prompt line.
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.AllButtons
                    onClicked: quickChatInput.forceActiveFocus()
                }

                RowLayout {
                    id: composerRow
                    width: parent.width
                    spacing: 6

                    Text {
                        id: promptSymbol
                        objectName: "syncplayQuickChatPrompt"
                        text: ">"
                        textFormat: Text.PlainText
                        color: root.textPrimary
                        font.family: root.fontBody
                        font.pixelSize: root.fontSizePx
                        font.bold: true
                        style: root.bgOpacity < 0.35 ? Text.Outline : Text.Normal
                        styleColor: "#CC000000"
                    }

                    Item {
                        Layout.fillWidth: true
                        implicitHeight: Math.max(root.fontSizePx + 6, quickChatInput.contentHeight + 2)

                        TextInput {
                            id: quickChatInput
                            objectName: "syncplayQuickChatInput"
                            anchors.fill: parent
                            verticalAlignment: TextInput.AlignVCenter
                            color: root.textPrimary
                            selectionColor: "#4DFFFFFF"
                            selectedTextColor: root.textPrimary
                            font.family: root.fontBody
                            font.pixelSize: root.fontSizePx
                            clip: true
                            enabled: root.quickChatOpen && root.isConnected

                            onActiveFocusChanged: {
                                if (!activeFocus && root.quickChatOpen) {
                                    root.closeQuickChat();
                                }
                            }

                            Keys.onReturnPressed: function(event) {
                                if (inputMethodComposing) {
                                    event.accepted = false;
                                    return;
                                }
                                event.accepted = true;
                                root.submitQuickChat();
                            }

                            Keys.onEnterPressed: function(event) {
                                if (inputMethodComposing) {
                                    event.accepted = false;
                                    return;
                                }
                                event.accepted = true;
                                root.submitQuickChat();
                            }

                            Keys.onPressed: function(event) {
                                if (event.key === Qt.Key_Escape) {
                                    event.accepted = true;
                                }
                            }

                            Keys.onReleased: function(event) {
                                if (event.key === Qt.Key_Escape) {
                                    event.accepted = true;
                                    if (!event.isAutoRepeat) {
                                        root.closeQuickChat();
                                    }
                                }
                            }

                            Text {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                text: root.client && root.client.room
                                      ? ("Message " + root.client.room + "...")
                                      : "Type a message..."
                                textFormat: Text.PlainText
                                color: root.textMuted
                                font.family: root.fontBody
                                font.pixelSize: root.fontSizePx
                                style: root.bgOpacity < 0.35 ? Text.Outline : Text.Normal
                                styleColor: "#CC000000"
                                elide: Text.ElideRight
                                visible: !quickChatInput.text
                            }
                        }
                    }
                }
            }
        }
    }
}
