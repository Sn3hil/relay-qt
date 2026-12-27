import QtQuick
import QtQuick.Layouts
import QtQuick.Window

Item {
    id: root
    property var pluginApi: null
    property var theme: null

    readonly property var client: (pluginApi && pluginApi.syncplay) ? pluginApi.syncplay : null
    readonly property bool isConnected: Boolean(client && client.connected)
    readonly property bool macTitlebarOverlay: Qt.platform.os === "osx" &&
                                               Window.window !== null &&
                                               Window.window.visibility !== Window.FullScreen

    readonly property color textPrimary: theme ? theme.osdText : "#FFFFFF"
    readonly property color textMuted: theme ? theme.textMuted : "#C0C0C8"
    readonly property color accentColor: theme ? theme.osdAccent : "#FFFFFF"
    readonly property string fontBody: theme ? theme.fontFamilyBody : "sans-serif"
    readonly property int maxVisibleMessages: 3
    readonly property int messageLifetimeMs: 5000

    property int fontSizePx: 13
    property bool overlayEnabled: true
    property bool quickChatOpen: false
    property var recentHistory: []
    property int _nextMsgId: 1

    signal releaseFocusRequested()

    Component.onCompleted: {
        syncSettings();
        rebuildRecentHistory();
    }

    onPluginApiChanged: {
        syncSettings();
        rebuildRecentHistory();
    }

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
        fontSizePx = clampInt(pluginApi.settings.get("fontSize"), 10, 18, 12) + 1;
        var enabledVal = pluginApi.settings.get("chatOverlayEnabled");
        overlayEnabled = (enabledVal === undefined || enabledVal === null) ? true : Boolean(enabledVal);
        if (!overlayEnabled) {
            overlayMessages.clear();
            expireTimer.stop();
            closeQuickChat();
        }
    }

    function rebuildRecentHistory() {
        if (!client || !client.chatMessages) {
            recentHistory = [];
            return;
        }
        var all = client.chatMessages;
        var start = Math.max(0, all.length - maxVisibleMessages);
        var slice = [];
        for (var i = start; i < all.length; ++i) {
            slice.push(all[i]);
        }
        recentHistory = slice;
    }

    function pushOverlayMessage(sender, message, timestamp, isSystem) {
        if (!overlayEnabled || !message || message.length === 0) return;
        var now = Date.now();
        overlayMessages.append({
            msgId: _nextMsgId++,
            sender: sender || "",
            message: message,
            timestamp: timestamp || "",
            isSystem: Boolean(isSystem),
            expireAt: now + messageLifetimeMs
        });
        while (overlayMessages.count > maxVisibleMessages) {
            overlayMessages.remove(0);
        }
        if (!expireTimer.running) {
            expireTimer.start();
        }
    }

    function openQuickChat() {
        if (!isConnected || !overlayEnabled) return false;
        if (quickChatOpen) {
            quickChatInput.forceActiveFocus();
            return true;
        }
        rebuildRecentHistory();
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

    Timer {
        id: expireTimer
        interval: 250
        repeat: true
        running: false
        onTriggered: {
            if (root.quickChatOpen) return;
            var now = Date.now();
            for (var i = overlayMessages.count - 1; i >= 0; --i) {
                if (overlayMessages.get(i).expireAt <= now) {
                    overlayMessages.remove(i);
                }
            }
            if (overlayMessages.count === 0) {
                stop();
            }
        }
    }

    Connections {
        target: pluginApi ? pluginApi.actions : null
        function onTriggered(actionId) {
            if (actionId === "open_quick_chat") {
                root.openQuickChat();
            }
        }
    }

    Connections {
        target: pluginApi ? pluginApi.settings : null
        function onChanged(key) {
            if (key === "fontSize" || key === "chatOverlayEnabled") {
                root.syncSettings();
            }
        }
    }

    Connections {
        target: root.client
        function onChatMessageAdded(sender, message, timestamp, isSystem) {
            root.pushOverlayMessage(sender, message, timestamp, isSystem);
        }
        function onChatMessagesChanged() {
            if (root.quickChatOpen) {
                root.rebuildRecentHistory();
            }
        }
        function onConnectionChanged() {
            if (!root.isConnected) {
                overlayMessages.clear();
                expireTimer.stop();
                recentHistory = [];
                if (root.quickChatOpen) {
                    root.closeQuickChat();
                }
            }
        }
    }

    Column {
        id: overlayStack
        visible: root.overlayEnabled
        anchors.left: parent.left
        anchors.leftMargin: 20
        anchors.top: parent.top
        anchors.topMargin: root.macTitlebarOverlay ? 104 : 84
        width: Math.max(220, Math.min(420, root.width * 0.36))
        spacing: 6

        Rectangle {
            id: composerBox
            width: parent.width
            height: root.quickChatOpen ? Math.max(38, root.fontSizePx + 24) : 0
            opacity: root.quickChatOpen ? 1.0 : 0.0
            visible: root.quickChatOpen || opacity > 0.01
            radius: 10
            color: "#D9141416"
            border.color: quickChatInput.activeFocus ? "#66FFFFFF" : "#33FFFFFF"
            border.width: 1
            clip: true

            Behavior on opacity {
                NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
            }

            // Swallow pointer events only inside the open composer box.
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
                onClicked: quickChatInput.forceActiveFocus()
            }

            TextInput {
                id: quickChatInput
                objectName: "syncplayQuickChatInput"
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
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
                          ? ("Chat in " + root.client.room + "... (Enter to send, Esc to close)")
                          : "Type a message..."
                    textFormat: Text.PlainText
                    color: root.textMuted
                    font.family: root.fontBody
                    font.pixelSize: Math.max(11, root.fontSizePx - 1)
                    elide: Text.ElideRight
                    visible: !quickChatInput.text
                }
            }
        }

        // Live fading chat pills when the composer is closed.
        ListView {
            id: toastList
            objectName: "syncplayOverlayToasts"
            visible: !root.quickChatOpen && count > 0
            width: parent.width
            height: contentHeight
            interactive: false
            spacing: 5
            model: overlayMessages

            add: Transition {
                NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 160 }
                NumberAnimation { property: "x"; from: -8; to: 0; duration: 180; easing.type: Easing.OutCubic }
            }
            remove: Transition {
                NumberAnimation { property: "opacity"; to: 0.0; duration: 280 }
            }
            displaced: Transition {
                NumberAnimation { property: "y"; duration: 160; easing.type: Easing.OutCubic }
            }

            delegate: Rectangle {
                required property string sender
                required property string message
                required property string timestamp
                required property bool isSystem

                width: Math.min(toastList.width, Math.ceil(msgText.contentWidth) + 22)
                height: Math.ceil(msgText.contentHeight) + 12
                radius: 9
                color: isSystem ? "#99141416" : "#BF141416"
                border.color: isSystem ? "#1FFFFFFF" : "#2EFFFFFF"
                border.width: 1

                Text {
                    id: msgText
                    anchors.left: parent.left
                    anchors.leftMargin: 11
                    anchors.top: parent.top
                    anchors.topMargin: 6
                    width: toastList.width - 22
                    text: isSystem
                          ? message
                          : (sender + ": " + message)
                    textFormat: Text.PlainText
                    color: isSystem ? root.textMuted : root.textPrimary
                    font.family: root.fontBody
                    font.pixelSize: isSystem ? Math.max(10, root.fontSizePx - 1) : root.fontSizePx
                    font.italic: isSystem
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                }
            }
        }

        // Recent message context while composing a reply.
        Column {
            objectName: "syncplayOverlayHistory"
            visible: root.quickChatOpen && root.recentHistory.length > 0
            width: parent.width
            spacing: 5

            Repeater {
                model: root.recentHistory
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool isSys: Boolean(modelData.isSystem)

                    width: Math.min(overlayStack.width, Math.ceil(histText.contentWidth) + 22)
                    height: Math.ceil(histText.contentHeight) + 12
                    radius: 9
                    color: isSys ? "#A6141416" : "#CC141416"
                    border.color: isSys ? "#1FFFFFFF" : "#2EFFFFFF"
                    border.width: 1

                    Text {
                        id: histText
                        anchors.left: parent.left
                        anchors.leftMargin: 11
                        anchors.top: parent.top
                        anchors.topMargin: 6
                        width: overlayStack.width - 22
                        text: isSys
                              ? ("[" + modelData.timestamp + "] " + modelData.message)
                              : (modelData.sender + " (" + modelData.timestamp + "): " + modelData.message)
                        textFormat: Text.PlainText
                        color: isSys ? root.textMuted : root.textPrimary
                        font.family: root.fontBody
                        font.pixelSize: isSys ? Math.max(10, root.fontSizePx - 1) : root.fontSizePx
                        font.italic: isSys
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }
}
