import QtQuick
import QtQuick.Layouts
import Relay.Plugins 1.0

Item {
    id: root
    property var pluginApi: null
    property var theme: null

    readonly property color bgSurface: theme ? theme.surfaceDialog : "#141416"
    readonly property color bgElevated: theme ? theme.surfaceElevated : "#202023"
    readonly property color bgMenu: theme ? theme.surfaceMenu : "#171719"
    readonly property color bgActive: theme ? theme.surfaceActiveRow : "#343438"
    readonly property color borderCol: theme ? theme.surfaceBorder : "#3A3A40"
    readonly property color borderStrong: theme ? theme.surfaceBorderStrong : "#66666E"
    readonly property color textPrimary: theme ? theme.textPrimary : "#FFFFFF"
    readonly property color textSecondary: theme ? theme.textSecondary : "#D4D4DC"
    readonly property color textMuted: theme ? theme.textMuted : "#ADADB5"
    readonly property color ctaBg: theme ? theme.primaryCtaBg : "#FFFFFF"
    readonly property color ctaFg: theme ? theme.primaryCtaFg : "#000000"
    readonly property color accentCol: theme ? theme.accent : "#FFFFFF"
    readonly property string fontBody: theme ? theme.fontFamilyBody : "sans-serif"

    property bool settingsOpen: false
    property bool resizingWidth: false
    property bool showPassword: false
    property bool chatOverlayEnabled: true
    property int chatOverlayOpacity: 0
    property int chatOverlayFontSize: 14
    property int fontSizePx: 12
    property int sidebarWidthPx: 340
    readonly property int requestedWidth: sidebarWidthPx
    readonly property real uiScale: Math.max(0.85, Math.min(1.35, sidebarWidthPx / 340.0))
    readonly property int fsTitle: Math.round(fontSizePx * 1.35)
    readonly property int fsBody: fontSizePx
    readonly property int fsSmall: Math.max(9, fontSizePx - 1)
    readonly property int ctrlHeight: Math.max(30, Math.round(34 * uiScale))

    readonly property bool hasSharedClient: Boolean(pluginApi && pluginApi.syncplay)
    readonly property var client: hasSharedClient ? pluginApi.syncplay : fallbackClient

    SyncplayClient {
        id: fallbackClient
        onSyncError: function(msg) {
            if (!root.hasSharedClient && pluginApi) {
                pluginApi.ui.showToast("Syncplay: " + msg, "error");
            }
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

    property bool _initialized: false

    onPluginApiChanged: initializeFromApi()
    Component.onCompleted: initializeFromApi()
    Component.onDestruction: if (settingsOpen) commitSettingsFields()
    onVisibleChanged: if (!visible && settingsOpen) commitSettingsFields()

    function clampInt(val, minV, maxV, fallbackV) {
        var n = Number(val);
        if (isNaN(n)) return fallbackV;
        return Math.max(minV, Math.min(maxV, Math.round(n)));
    }

    function effectiveChatOverlayEnabled() {
        if (!pluginApi) return true;
        var val = pluginApi.settings.get("chatOverlayEnabled");
        return (val === undefined || val === null) ? true : Boolean(val);
    }

    function effectiveChatOverlayOpacity() {
        if (!pluginApi) return 0;
        return clampInt(pluginApi.settings.get("chatOverlayOpacity"), 0, 100, 0);
    }

    function effectiveChatOverlayFontSize() {
        if (!pluginApi) return 14;
        return clampInt(pluginApi.settings.get("chatOverlayFontSize"), 10, 28, 14);
    }

    function syncAppearanceFromSettings() {
        if (!pluginApi) return;
        fontSizePx = clampInt(pluginApi.settings.get("fontSize"), 10, 18, 12);
        sidebarWidthPx = clampInt(pluginApi.settings.get("sidebarWidth"), 260, 560, 340);
        chatOverlayEnabled = effectiveChatOverlayEnabled();
        chatOverlayOpacity = effectiveChatOverlayOpacity();
        chatOverlayFontSize = effectiveChatOverlayFontSize();
    }

    function effectiveTlsMode() {
        if (!pluginApi) return "auto";
        var mode = pluginApi.settings.get("tlsMode");
        if (mode === "auto" || mode === "required" || mode === "off") return mode;
        return "auto";
    }

    function loadSettingsFields() {
        if (!pluginApi) return;
        hostEdit.setSyncedText(pluginApi.settings.get("host") || "syncplay.pl");
        portEdit.setSyncedText(String(clampInt(pluginApi.settings.get("port"), 1, 65535, 8999)));
        tlsModeSelector.selectedValue = effectiveTlsMode();
        selfSignedToggle.checked = Boolean(pluginApi.settings.get("allowSelfSignedTls"));
        userEdit.setSyncedText(pluginApi.settings.get("username") || "relay-user");
        settingsRoomEdit.setSyncedText(pluginApi.settings.get("room") || "relay-room");
        passwordEdit.setSyncedText(pluginApi.settings.get("password") || "");
        autoConnectToggle.checked = Boolean(pluginApi.settings.get("autoConnect"));
        chatOverlayToggle.checked = effectiveChatOverlayEnabled();
        syncAppearanceFromSettings();
    }

    function commitSettingsFields() {
        if (!pluginApi) return;
        var hostVal = hostEdit.text.trim();
        pluginApi.settings.set("host", hostVal.length > 0 ? hostVal : "syncplay.pl");

        var parsedPort = parseInt(portEdit.text.trim(), 10);
        var portVal = (!isNaN(parsedPort) && parsedPort >= 1 && parsedPort <= 65535) ? parsedPort : 8999;
        pluginApi.settings.set("port", portVal);
        portEdit.setSyncedText(String(portVal));

        pluginApi.settings.set("tlsMode", tlsModeSelector.selectedValue);
        pluginApi.settings.set("allowSelfSignedTls", selfSignedToggle.checked);

        var userVal = userEdit.text.trim();
        pluginApi.settings.set("username", userVal.length > 0 ? userVal : "relay-user");

        var roomVal = settingsRoomEdit.text.trim();
        var finalRoom = roomVal.length > 0 ? roomVal : "relay-room";
        pluginApi.settings.set("room", finalRoom);
        if (!roomInput.activeFocus) roomInput.text = finalRoom;

        pluginApi.settings.set("password", passwordEdit.text);
        pluginApi.settings.set("autoConnect", autoConnectToggle.checked);
        pluginApi.settings.set("chatOverlayEnabled", chatOverlayToggle.checked);
    }

    function initializeFromApi() {
        if (!pluginApi || _initialized) return;
        _initialized = true;
        if (!hasSharedClient) {
            fallbackClient.attachPlayer(pluginApi.player);
        }
        syncAppearanceFromSettings();
        roomInput.text = pluginApi.settings.get("room") || "";
        if (pluginApi.settings.get("autoConnect") === true &&
            !client.connected && !client.connecting && !client.hasError &&
            client.chatMessages.length === 0) {
            connectWithSettings();
        }
    }

    Connections {
        target: pluginApi ? pluginApi.settings : null
        function onChanged(key, value) {
            if (key === "room") {
                var r = value ? String(value) : "";
                if (!roomInput.activeFocus) roomInput.text = r;
                if (root.settingsOpen && !settingsRoomEdit.fieldFocused) settingsRoomEdit.setSyncedText(r);
            } else if (key === "fontSize" || key === "sidebarWidth" ||
                       key === "chatOverlayEnabled" || key === "chatOverlayOpacity" ||
                       key === "chatOverlayFontSize") {
                root.syncAppearanceFromSettings();
                if (root.settingsOpen && key === "chatOverlayEnabled") {
                    chatOverlayToggle.checked = root.chatOverlayEnabled;
                }
            } else if (root.settingsOpen) {
                if (key === "host" && !hostEdit.fieldFocused) hostEdit.setSyncedText(String(value || ""));
                else if (key === "port" && !portEdit.fieldFocused) portEdit.setSyncedText(String(value || 8999));
                else if (key === "tlsMode") tlsModeSelector.selectedValue = String(value || "auto");
                else if (key === "allowSelfSignedTls") selfSignedToggle.checked = Boolean(value);
                else if (key === "username" && !userEdit.fieldFocused) userEdit.setSyncedText(String(value || ""));
                else if (key === "autoConnect") autoConnectToggle.checked = Boolean(value);
            }
        }
    }

    function connectWithSettings() {
        if (!pluginApi) return;
        if (settingsOpen) {
            commitSettingsFields();
            settingsOpen = false;
        }
        var typedRoom = roomInput.text.trim();
        if (typedRoom.length > 0 && typedRoom !== (pluginApi.settings.get("room") || "")) {
            pluginApi.settings.set("room", typedRoom);
        }
        var host = pluginApi.settings.get("host") || "syncplay.pl";
        var port = clampInt(pluginApi.settings.get("port"), 1, 65535, 8999);
        var tlsMode = effectiveTlsMode();
        var allowSelfSigned = Boolean(pluginApi.settings.get("allowSelfSignedTls"));
        var user = pluginApi.settings.get("username") || "relay-user";
        var room = typedRoom.length > 0 ? typedRoom : (pluginApi.settings.get("room") || "relay-room");
        var pass = pluginApi.settings.get("password") || "";
        client.connectToServer(host, port, tlsMode, allowSelfSigned, user, room, pass);
    }

    function summaryHostPortTls() {
        if (!pluginApi) return "";
        var h = String(pluginApi.settings.get("host") || "syncplay.pl");
        var p = clampInt(pluginApi.settings.get("port"), 1, 65535, 8999);
        var t = effectiveTlsMode();
        var tlsLabel = (t === "off") ? "Plain" : (t === "required" ? "TLS Req" : "TLS Auto");
        return h + ":" + p + " · " + tlsLabel;
    }

    component SidebarIcon: Text {
        property string icon: ""
        property real size: 18
        text: icon
        textFormat: Text.PlainText
        font.family: "Material Symbols Rounded"
        font.pixelSize: size
        font.variableAxes: ({ "FILL": 1.0 })
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        renderType: Text.QtRendering
    }

    component CompactTextField: ColumnLayout {
        id: cfRoot
        property string label: ""
        property string placeholder: ""
        property bool secret: false
        property bool numericOnly: false
        property alias text: cfInput.text
        readonly property bool fieldFocused: cfInput.activeFocus
        signal editingDone()

        function setSyncedText(v) {
            var next = v !== undefined && v !== null ? String(v) : "";
            if (cfInput.text !== next) cfInput.text = next;
        }

        Layout.fillWidth: true
        spacing: 4

        Text {
            Layout.fillWidth: true
            text: cfRoot.label
            textFormat: Text.PlainText
            color: root.textSecondary
            font.family: root.fontBody
            font.pixelSize: root.fsSmall
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Rectangle {
                Layout.fillWidth: true
                height: root.ctrlHeight
                radius: 8
                color: root.bgElevated
                border.color: cfInput.activeFocus ? root.borderStrong : root.borderCol
                border.width: 1
                clip: true

                TextInput {
                    id: cfInput
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    color: root.textPrimary
                    font.family: root.fontBody
                    font.pixelSize: root.fsBody
                    clip: true
                    echoMode: (cfRoot.secret && !root.showPassword) ? TextInput.Password : TextInput.Normal
                    inputMethodHints: cfRoot.numericOnly ? Qt.ImhDigitsOnly : Qt.ImhNone
                    onEditingFinished: cfRoot.editingDone()

                    Text {
                        anchors.fill: parent
                        verticalAlignment: Text.AlignVCenter
                        text: cfRoot.placeholder
                        color: root.textMuted
                        font.family: root.fontBody
                        font.pixelSize: root.fsBody
                        elide: Text.ElideRight
                        visible: !cfInput.text
                    }
                }
            }

            Rectangle {
                visible: cfRoot.secret
                implicitWidth: Math.max(46, showLbl.implicitWidth + 16)
                height: root.ctrlHeight
                radius: 8
                color: root.bgElevated
                border.color: root.borderCol
                border.width: 1

                Text {
                    id: showLbl
                    anchors.centerIn: parent
                    text: root.showPassword ? "Hide" : "Show"
                    textFormat: Text.PlainText
                    color: root.textSecondary
                    font.family: root.fontBody
                    font.pixelSize: root.fsSmall
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.showPassword = !root.showPassword
                }
            }
        }
    }

    component CompactToggleRow: RowLayout {
        id: tgRoot
        property string label: ""
        property string description: ""
        property bool checked: false
        signal toggled(bool nextValue)

        Layout.fillWidth: true
        spacing: 8

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                Layout.fillWidth: true
                text: tgRoot.label
                textFormat: Text.PlainText
                color: root.textSecondary
                font.family: root.fontBody
                font.pixelSize: root.fsBody
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
            }
            Text {
                visible: tgRoot.description.length > 0
                Layout.fillWidth: true
                text: tgRoot.description
                textFormat: Text.PlainText
                color: root.textMuted
                font.family: root.fontBody
                font.pixelSize: root.fsSmall
                wrapMode: Text.WordWrap
            }
        }

        Rectangle {
            width: 40
            height: 22
            radius: 11
            color: tgRoot.checked ? root.ctaBg : root.bgElevated
            border.color: tgRoot.checked ? root.ctaBg : root.borderCol
            border.width: 1

            Rectangle {
                width: 16
                height: 16
                radius: 8
                anchors.verticalCenter: parent.verticalCenter
                x: tgRoot.checked ? 21 : 3
                color: tgRoot.checked ? root.ctaFg : root.textSecondary
                Behavior on x { NumberAnimation { duration: 110 } }
            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    tgRoot.checked = !tgRoot.checked;
                    tgRoot.toggled(tgRoot.checked);
                }
            }
        }
    }

    component CompactSliderRow: ColumnLayout {
        id: slRoot
        property string label: ""
        property string valueText: ""
        property real value: 0
        property real from: 0
        property real to: 100
        property real stepSize: 1
        property real defaultValue: 0
        signal valueEdited(real nextValue)
        signal draggingChanged(bool active)

        readonly property real range: Math.max(0.0001, to - from)
        readonly property real ratio: Math.max(0.0, Math.min(1.0, (value - from) / range))

        function applyMouseX(mx, trackWidth) {
            var r = Math.max(0.0, Math.min(1.0, mx / Math.max(1.0, trackWidth)));
            var raw = from + r * range;
            var stepped = from + Math.round((raw - from) / stepSize) * stepSize;
            var clamped = Math.max(from, Math.min(to, stepped));
            if (Math.abs(clamped - value) > 0.0001) {
                slRoot.valueEdited(clamped);
            }
        }

        Layout.fillWidth: true
        spacing: 4

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Text {
                Layout.fillWidth: true
                text: slRoot.label
                textFormat: Text.PlainText
                color: root.textSecondary
                font.family: root.fontBody
                font.pixelSize: root.fsSmall
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }

            Text {
                text: slRoot.valueText
                textFormat: Text.PlainText
                color: root.textPrimary
                font.family: root.fontBody
                font.pixelSize: root.fsSmall
                font.weight: Font.DemiBold
            }

            Rectangle {
                visible: Math.abs(slRoot.value - slRoot.defaultValue) > (slRoot.stepSize * 0.25)
                implicitWidth: resetSlLbl.implicitWidth + 10
                height: 20
                radius: 10
                color: root.bgElevated
                border.color: root.borderCol
                border.width: 1
                Text {
                    id: resetSlLbl
                    anchors.centerIn: parent
                    text: "Reset"
                    textFormat: Text.PlainText
                    color: root.textMuted
                    font.family: root.fontBody
                    font.pixelSize: Math.max(9, root.fsSmall - 1)
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: slRoot.valueEdited(slRoot.defaultValue)
                }
            }
        }

        Item {
            id: slTrackArea
            Layout.fillWidth: true
            height: 22

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                height: 5
                radius: 2.5
                color: root.bgElevated

                Rectangle {
                    height: parent.height
                    width: parent.width * slRoot.ratio
                    radius: 2.5
                    color: root.accentCol
                }
            }

            Rectangle {
                width: 14
                height: 14
                radius: 7
                anchors.verticalCenter: parent.verticalCenter
                x: Math.max(0, Math.min(parent.width - width, parent.width * slRoot.ratio - width / 2))
                color: root.ctaBg
                border.color: root.borderCol
                border.width: 1
            }

            MouseArea {
                anchors.fill: parent
                preventStealing: true
                cursorShape: Qt.PointingHandCursor
                onPressed: function(m) {
                    slRoot.draggingChanged(true);
                    slRoot.applyMouseX(m.x, width);
                }
                onPositionChanged: function(m) {
                    if (pressed) slRoot.applyMouseX(m.x, width);
                }
                onReleased: slRoot.draggingChanged(false)
                onCanceled: slRoot.draggingChanged(false)
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: root.bgSurface
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Math.max(12, Math.round(16 * root.uiScale))
        spacing: Math.max(8, Math.round(11 * root.uiScale))

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    text: root.settingsOpen ? "Syncplay Settings" : "Syncplay"
                    textFormat: Text.PlainText
                    color: root.textPrimary
                    font.family: root.fontBody
                    font.pixelSize: root.fsTitle
                    font.bold: true
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Text {
                    text: client.statusText
                    textFormat: Text.PlainText
                    color: client.connected ? "#57D996" : (client.hasError ? "#F27474" : root.textMuted)
                    font.family: root.fontBody
                    font.pixelSize: root.fsSmall
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }

            Rectangle {
                id: settingsBtn
                width: Math.max(30, root.ctrlHeight - 2)
                height: Math.max(30, root.ctrlHeight - 2)
                radius: height / 2
                color: root.settingsOpen ? root.bgActive : (settingsHover.containsMouse ? root.bgElevated : "transparent")
                border.color: root.settingsOpen ? root.borderStrong : root.borderCol
                border.width: 1

                SidebarIcon {
                    anchors.centerIn: parent
                    icon: root.settingsOpen ? "close" : "settings"
                    size: Math.max(15, root.fsBody + 4)
                    color: root.textPrimary
                }

                MouseArea {
                    id: settingsHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (root.settingsOpen) {
                            root.commitSettingsFields();
                            root.settingsOpen = false;
                        } else {
                            root.loadSettingsFields();
                            root.settingsOpen = true;
                        }
                    }
                }
            }

            Rectangle {
                implicitWidth: connLbl.implicitWidth + 18
                height: Math.max(30, root.ctrlHeight - 2)
                radius: height / 2
                color: client.connected ? root.bgElevated : root.ctaBg
                border.color: client.connected ? root.borderCol : root.ctaBg
                border.width: 1

                Text {
                    id: connLbl
                    anchors.centerIn: parent
                    text: client.connected ? "Leave" : (client.connecting ? "..." : "Join")
                    textFormat: Text.PlainText
                    color: client.connected ? root.textPrimary : root.ctaFg
                    font.family: root.fontBody
                    font.pixelSize: root.fsSmall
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

        // Room + Chat View
        ColumnLayout {
            visible: !root.settingsOpen
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Math.max(8, Math.round(10 * root.uiScale))

            ColumnLayout {
                visible: !client.connected && !client.connecting
                Layout.fillWidth: true
                spacing: 6

                Rectangle {
                    Layout.fillWidth: true
                    height: root.ctrlHeight
                    radius: 8
                    color: root.bgElevated
                    border.color: roomInput.activeFocus ? root.borderStrong : root.borderCol
                    border.width: 1
                    clip: true

                    TextInput {
                        id: roomInput
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        clip: true
                        verticalAlignment: TextInput.AlignVCenter
                        color: root.textPrimary
                        font.family: root.fontBody
                        font.pixelSize: root.fsBody
                        onEditingFinished: if (pluginApi) pluginApi.settings.set("room", text.trim())
                        Text {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: "Room name"
                            color: root.textMuted
                            font.family: root.fontBody
                            font.pixelSize: root.fsBody
                            visible: !parent.text
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Text {
                        Layout.fillWidth: true
                        text: root.summaryHostPortTls()
                        textFormat: Text.PlainText
                        color: root.textMuted
                        font.family: root.fontBody
                        font.pixelSize: root.fsSmall
                        elide: Text.ElideMiddle
                    }

                    Text {
                        text: "Configure"
                        textFormat: Text.PlainText
                        color: root.textSecondary
                        font.family: root.fontBody
                        font.pixelSize: root.fsSmall
                        font.underline: true
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.loadSettingsFields();
                                root.settingsOpen = true;
                            }
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: "Room (" + client.participants.length + ")"
                    textFormat: Text.PlainText
                    color: root.textMuted
                    font.family: root.fontBody
                    font.pixelSize: root.fsSmall
                    font.bold: true
                }

                Rectangle {
                    visible: client.connected
                    implicitWidth: readyRow.implicitWidth + 14
                    height: 24
                    radius: 12
                    color: client.ready ? "#1F3F2E" : root.bgElevated
                    border.color: client.ready ? "#57D996" : root.borderCol
                    border.width: 1

                    RowLayout {
                        id: readyRow
                        anchors.centerIn: parent
                        spacing: 4
                        SidebarIcon {
                            icon: client.ready ? "check_circle" : "radio_button_unchecked"
                            size: Math.max(12, root.fsSmall + 1)
                            color: client.ready ? "#57D996" : root.textMuted
                        }
                        Text {
                            text: client.ready ? "Ready" : "Not Ready"
                            textFormat: Text.PlainText
                            color: client.ready ? "#57D996" : root.textSecondary
                            font.family: root.fontBody
                            font.pixelSize: Math.max(9, root.fsSmall - 1)
                            font.weight: Font.DemiBold
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: client.toggleReady()
                    }
                }
            }

            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(132, Math.max(34, count * (root.fsBody + 18)))
                model: client.participants
                clip: true
                spacing: 4
                delegate: Rectangle {
                    required property var modelData
                    width: ListView.view.width
                    height: root.fsBody + 16
                    radius: 6
                    color: root.bgElevated
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 6

                        SidebarIcon {
                            visible: Boolean(modelData.hasReady)
                            icon: modelData.isReady ? "check_circle" : "schedule"
                            size: Math.max(12, root.fsSmall + 1)
                            color: modelData.isReady ? "#57D996" : root.textMuted
                        }

                        Text {
                            Layout.maximumWidth: parent.width * 0.52
                            text: modelData.username + (modelData.isSelf ? " (you)" : "")
                            textFormat: Text.PlainText
                            color: root.textPrimary
                            font.family: root.fontBody
                            font.pixelSize: root.fsBody
                            font.bold: modelData.isSelf
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: modelData.filename || ""
                            textFormat: Text.PlainText
                            color: root.textMuted
                            font.family: root.fontBody
                            font.pixelSize: root.fsSmall
                            horizontalAlignment: Text.AlignRight
                            elide: Text.ElideMiddle
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: "Room Chat"
                    textFormat: Text.PlainText
                    color: root.textMuted
                    font.family: root.fontBody
                    font.pixelSize: root.fsSmall
                    font.bold: true
                }

                Rectangle {
                    implicitWidth: overlayToggleRow.implicitWidth + 14
                    height: 24
                    radius: 12
                    color: root.chatOverlayEnabled ? "#1F3F2E" : root.bgElevated
                    border.color: root.chatOverlayEnabled ? "#57D996" : root.borderCol
                    border.width: 1

                    RowLayout {
                        id: overlayToggleRow
                        anchors.centerIn: parent
                        spacing: 4
                        SidebarIcon {
                            icon: root.chatOverlayEnabled ? "check_circle" : "radio_button_unchecked"
                            size: Math.max(12, root.fsSmall + 1)
                            color: root.chatOverlayEnabled ? "#57D996" : root.textMuted
                        }
                        Text {
                            text: "Overlay"
                            textFormat: Text.PlainText
                            color: root.chatOverlayEnabled ? "#57D996" : root.textSecondary
                            font.family: root.fontBody
                            font.pixelSize: Math.max(9, root.fsSmall - 1)
                            font.weight: Font.DemiBold
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            var next = !root.chatOverlayEnabled;
                            root.chatOverlayEnabled = next;
                            if (pluginApi) pluginApi.settings.set("chatOverlayEnabled", next);
                        }
                    }
                }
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
                        font.family: root.fontBody
                        font.pixelSize: root.fsBody
                        wrapMode: Text.WordWrap
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                height: Math.max(34, root.ctrlHeight + 4)
                radius: 10
                color: root.bgElevated
                border.color: chatInput.activeFocus ? root.borderStrong : root.borderCol
                border.width: 1

                TextInput {
                    id: chatInput
                    anchors.fill: parent
                    anchors.margins: 10
                    clip: true
                    verticalAlignment: TextInput.AlignVCenter
                    color: root.textPrimary
                    font.family: root.fontBody
                    font.pixelSize: root.fsBody
                    enabled: client.connected
                    onAccepted: {
                        client.sendChat(text);
                        text = "";
                    }
                    Text {
                        anchors.fill: parent
                        verticalAlignment: Text.AlignVCenter
                        text: client.connected ? "Send chat message..." : "Join a room to chat"
                        color: root.textMuted
                        font.family: root.fontBody
                        font.pixelSize: root.fsBody
                        visible: !parent.text
                    }
                }
            }
        }

        // In-Sidebar Settings View (strictly constrained inside sidebar bounds)
        Flickable {
            id: settingsFlick
            visible: root.settingsOpen
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: width
            contentHeight: settingsCol.implicitHeight + 12
            boundsBehavior: Flickable.StopAtBounds

            ColumnLayout {
                id: settingsCol
                width: settingsFlick.width
                spacing: 12

                Text {
                    text: "APPEARANCE"
                    textFormat: Text.PlainText
                    color: root.textMuted
                    font.family: root.fontBody
                    font.pixelSize: Math.max(9, root.fsSmall - 1)
                    font.bold: true
                }

                CompactSliderRow {
                    label: "Font Size"
                    valueText: root.fontSizePx + " px"
                    value: root.fontSizePx
                    from: 10
                    to: 18
                    stepSize: 1
                    defaultValue: 12
                    onValueEdited: function(v) {
                        var next = Math.round(v);
                        root.fontSizePx = next;
                        if (pluginApi) pluginApi.settings.set("fontSize", next);
                    }
                }

                CompactSliderRow {
                    label: "Sidebar Interface Size"
                    valueText: root.sidebarWidthPx + " px"
                    value: root.sidebarWidthPx
                    from: 260
                    to: 560
                    stepSize: 10
                    defaultValue: 340
                    onDraggingChanged: function(active) {
                        root.resizingWidth = active;
                    }
                    onValueEdited: function(v) {
                        var next = Math.round(v);
                        root.sidebarWidthPx = next;
                        if (pluginApi) pluginApi.settings.set("sidebarWidth", next);
                    }
                }

                CompactToggleRow {
                    id: chatOverlayToggle
                    label: "In-Player Chat Overlay"
                    description: "Show live room messages over the video (clears after 5s of inactivity) and press Enter to reply."
                    onToggled: function(v) {
                        root.chatOverlayEnabled = v;
                        if (pluginApi) pluginApi.settings.set("chatOverlayEnabled", v);
                    }
                }

                CompactSliderRow {
                    visible: root.chatOverlayEnabled
                    label: "Overlay Background Opacity"
                    valueText: root.chatOverlayOpacity + "%"
                    value: root.chatOverlayOpacity
                    from: 0
                    to: 100
                    stepSize: 5
                    defaultValue: 0
                    onValueEdited: function(v) {
                        var next = Math.round(v);
                        root.chatOverlayOpacity = next;
                        if (pluginApi) pluginApi.settings.set("chatOverlayOpacity", next);
                    }
                }

                CompactSliderRow {
                    visible: root.chatOverlayEnabled
                    label: "Overlay Font Size"
                    valueText: root.chatOverlayFontSize + " px"
                    value: root.chatOverlayFontSize
                    from: 10
                    to: 28
                    stepSize: 1
                    defaultValue: 14
                    onValueEdited: function(v) {
                        var next = Math.round(v);
                        root.chatOverlayFontSize = next;
                        if (pluginApi) pluginApi.settings.set("chatOverlayFontSize", next);
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: root.borderCol
                }

                Text {
                    text: "SERVER & ROOM"
                    textFormat: Text.PlainText
                    color: root.textMuted
                    font.family: root.fontBody
                    font.pixelSize: Math.max(9, root.fsSmall - 1)
                    font.bold: true
                }

                CompactTextField {
                    id: hostEdit
                    label: "Server Host"
                    placeholder: "syncplay.pl or host:port"
                    onEditingDone: root.commitSettingsFields()
                }

                CompactTextField {
                    id: portEdit
                    label: "Server Port"
                    placeholder: "8999"
                    numericOnly: true
                    onEditingDone: root.commitSettingsFields()
                }

                ColumnLayout {
                    id: tlsModeSelector
                    property string selectedValue: "auto"
                    Layout.fillWidth: true
                    spacing: 4

                    Text {
                        text: "TLS Encryption"
                        textFormat: Text.PlainText
                        color: root.textSecondary
                        font.family: root.fontBody
                        font.pixelSize: root.fsSmall
                        font.weight: Font.DemiBold
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Repeater {
                            model: [
                                { label: "Auto", value: "auto" },
                                { label: "Required", value: "required" },
                                { label: "Off", value: "off" }
                            ]
                            delegate: Rectangle {
                                required property var modelData
                                readonly property bool active: tlsModeSelector.selectedValue === modelData.value
                                Layout.fillWidth: true
                                height: Math.max(28, root.ctrlHeight - 4)
                                radius: 7
                                color: active ? root.ctaBg : root.bgElevated
                                border.color: active ? root.ctaBg : root.borderCol
                                border.width: 1

                                Text {
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    textFormat: Text.PlainText
                                    color: active ? root.ctaFg : root.textSecondary
                                    font.family: root.fontBody
                                    font.pixelSize: root.fsSmall
                                    font.weight: active ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        tlsModeSelector.selectedValue = modelData.value;
                                        if (pluginApi) pluginApi.settings.set("tlsMode", modelData.value);
                                    }
                                }
                            }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: tlsModeSelector.selectedValue === "auto"
                              ? "Uses StartTLS when supported, otherwise connects over plain TCP."
                              : (tlsModeSelector.selectedValue === "required"
                                 ? "Fails if the server refuses StartTLS."
                                 : "Connects over plain TCP without StartTLS (good for Tailscale).")
                        textFormat: Text.PlainText
                        color: root.textMuted
                        font.family: root.fontBody
                        font.pixelSize: Math.max(9, root.fsSmall - 1)
                        wrapMode: Text.WordWrap
                    }
                }

                CompactToggleRow {
                    id: selfSignedToggle
                    label: "Allow Self-Signed Certs"
                    description: "Accept untrusted or Tailscale TLS certs."
                    onToggled: function(v) {
                        if (pluginApi) pluginApi.settings.set("allowSelfSignedTls", v);
                    }
                }

                CompactTextField {
                    id: userEdit
                    label: "Display Name"
                    placeholder: "relay-user"
                    onEditingDone: root.commitSettingsFields()
                }

                CompactTextField {
                    id: settingsRoomEdit
                    label: "Default Room"
                    placeholder: "relay-room"
                    onEditingDone: root.commitSettingsFields()
                }

                CompactTextField {
                    id: passwordEdit
                    label: "Room / Server Password"
                    placeholder: "Optional"
                    secret: true
                    onEditingDone: root.commitSettingsFields()
                }

                CompactToggleRow {
                    id: autoConnectToggle
                    label: "Auto-connect on Playback"
                    onToggled: function(v) {
                        if (pluginApi) pluginApi.settings.set("autoConnect", v);
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    spacing: 8

                    Rectangle {
                        Layout.fillWidth: true
                        height: root.ctrlHeight
                        radius: 8
                        color: root.ctaBg
                        Text {
                            anchors.centerIn: parent
                            width: parent.width - 12
                            horizontalAlignment: Text.AlignHCenter
                            text: (client.connected || client.connecting) ? "Save & Reconnect" : "Save & Join"
                            textFormat: Text.PlainText
                            color: root.ctaFg
                            font.family: root.fontBody
                            font.pixelSize: root.fsSmall
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.commitSettingsFields();
                                root.settingsOpen = false;
                                root.connectWithSettings();
                            }
                        }
                    }

                    Rectangle {
                        implicitWidth: Math.max(64, doneLbl.implicitWidth + 20)
                        height: root.ctrlHeight
                        radius: 8
                        color: root.bgElevated
                        border.color: root.borderCol
                        border.width: 1
                        Text {
                            id: doneLbl
                            anchors.centerIn: parent
                            text: "Done"
                            textFormat: Text.PlainText
                            color: root.textPrimary
                            font.family: root.fontBody
                            font.pixelSize: root.fsSmall
                            font.weight: Font.DemiBold
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.commitSettingsFields();
                                root.settingsOpen = false;
                            }
                        }
                    }
                }
            }
        }
    }
}
