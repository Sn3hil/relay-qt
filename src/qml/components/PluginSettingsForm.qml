import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var theme
    property var schema: []
    property var pluginApi: null
    property var pluginManager: null
    property var appController: null

    function localPath(url) {
        if (appController) return appController.localPathFromUrl(url);
        var s = url.toString();
        if (s.indexOf("file://") === 0) s = decodeURIComponent(s.slice(7));
        if (/^\/[A-Za-z]:\//.test(s)) s = s.slice(1);
        return s;
    }

    spacing: 12

    Repeater {
        model: root.schema

        delegate: Item {
            id: fieldItem
            required property var modelData
            readonly property string fieldKey: modelData.key || ""
            readonly property string fieldType: modelData.type || "string"
            readonly property bool isSlider: (fieldType === "int" || fieldType === "float") &&
                                             String(modelData.control || "") === "slider" &&
                                             modelData.min !== undefined && modelData.max !== undefined
            readonly property string pluginId: pluginApi ? String(pluginApi.id || "") : ""
            property var currentValue: pluginApi ? pluginApi.settings.get(fieldKey) : modelData.default
            readonly property var keyConflicts: {
                var _watch = pluginManager ? pluginManager.keybindConflicts : null;
                if (fieldType !== "keybind" || !pluginManager || !pluginId || !currentValue) return [];
                return pluginManager.conflictsForPluginSetting(pluginId, fieldKey, String(currentValue));
            }
            property bool recordingKey: false
            property bool showSecret: false
            property bool selectOpen: false

            Layout.fillWidth: true
            implicitHeight: fieldCol.implicitHeight

            Connections {
                target: pluginApi ? pluginApi.settings : null
                function onChanged(k, v) {
                    if (k === fieldItem.fieldKey) {
                        fieldItem.currentValue = v;
                    }
                }
            }

            Loader {
                id: fileDlgLoader
                active: fieldType === "file"
                sourceComponent: FileDialog {
                    title: "Select " + (modelData.label || fieldKey)
                    nameFilters: modelData.filters || ["All files (*)"]
                    onAccepted: {
                        if (pluginApi) pluginApi.settings.set(fieldKey, root.localPath(selectedFile));
                    }
                }
            }

            Loader {
                id: dirDlgLoader
                active: fieldType === "directory"
                sourceComponent: FolderDialog {
                    title: "Select " + (modelData.label || fieldKey)
                    onAccepted: {
                        if (pluginApi) pluginApi.settings.set(fieldKey, root.localPath(selectedFolder));
                    }
                }
            }

            ColumnLayout {
                id: fieldCol
                width: parent.width
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            text: modelData.label || fieldKey
                            textFormat: Text.PlainText
                            color: theme.textPrimary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                        Text {
                            visible: Boolean(modelData.description)
                            Layout.fillWidth: true
                            text: modelData.description || ""
                            textFormat: Text.PlainText
                            color: theme.textMuted
                            font.family: theme.fontFamilyBody
                            font.pixelSize: 11
                            wrapMode: Text.WordWrap
                        }
                    }

                    Rectangle {
                        visible: fieldType === "bool"
                        width: 44
                        height: 24
                        radius: 12
                        color: Boolean(fieldItem.currentValue) ? theme.primaryCtaBg : theme.surfaceElevated
                        border.color: Boolean(fieldItem.currentValue) ? theme.primaryCtaBg : theme.surfaceBorder
                        border.width: 1

                        Rectangle {
                            width: 18
                            height: 18
                            radius: 9
                            anchors.verticalCenter: parent.verticalCenter
                            x: Boolean(fieldItem.currentValue) ? 23 : 3
                            color: Boolean(fieldItem.currentValue) ? theme.primaryCtaFg : theme.textSecondary
                            Behavior on x { NumberAnimation { duration: 120 } }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (pluginApi) pluginApi.settings.set(fieldKey, !Boolean(fieldItem.currentValue))
                        }
                    }
                }

                RowLayout {
                    visible: fieldType === "string" || fieldType === "secret" || fieldType === "color"
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        visible: fieldType === "color"
                        width: 36
                        height: 36
                        radius: 8
                        color: String(fieldItem.currentValue || "#FFFFFF")
                        border.color: theme.surfaceBorder
                        border.width: 1
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 38
                        radius: 10
                        color: theme.surfaceElevated
                        border.color: txtInput.activeFocus ? theme.surfaceBorderStrong : theme.surfaceBorder
                        border.width: 1

                        TextInput {
                            id: txtInput
                            property bool dirtyText: false
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            verticalAlignment: TextInput.AlignVCenter
                            color: theme.textPrimary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: 13
                            echoMode: (fieldType === "secret" && !fieldItem.showSecret)
                                      ? TextInput.Password : TextInput.Normal

                            function syncFromModel() {
                                var next = (fieldItem.currentValue !== undefined && fieldItem.currentValue !== null)
                                           ? String(fieldItem.currentValue) : "";
                                if (text !== next) text = next;
                            }
                            function commitText() {
                                txtDebounce.stop();
                                if (!dirtyText) return;
                                dirtyText = false;
                                if (pluginApi) pluginApi.settings.set(fieldKey, text);
                            }

                            Timer {
                                id: txtDebounce
                                interval: 350
                                repeat: false
                                onTriggered: txtInput.commitText()
                            }

                            Connections {
                                target: fieldItem
                                function onCurrentValueChanged() {
                                    if (!txtInput.activeFocus && !txtInput.dirtyText) {
                                        txtInput.syncFromModel();
                                    }
                                }
                            }

                            Component.onCompleted: syncFromModel()
                            Component.onDestruction: commitText()
                            onTextEdited: {
                                dirtyText = true;
                                if (fieldType !== "secret") txtDebounce.restart();
                            }
                            onEditingFinished: commitText()
                            onActiveFocusChanged: if (!activeFocus) commitText()

                            Text {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                text: modelData.placeholder || ""
                                color: theme.textMuted
                                font.pixelSize: 13
                                visible: !txtInput.text
                            }
                        }
                    }

                    Rectangle {
                        visible: fieldType === "secret"
                        implicitWidth: 56
                        height: 38
                        radius: 10
                        color: theme.surfaceElevated
                        border.color: theme.surfaceBorder
                        border.width: 1
                        Text {
                            anchors.centerIn: parent
                            text: fieldItem.showSecret ? "Hide" : "Show"
                            textFormat: Text.PlainText
                            color: theme.textSecondary
                            font.pixelSize: 12
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: fieldItem.showSecret = !fieldItem.showSecret
                        }
                    }
                }

                RowLayout {
                    visible: (fieldType === "int" || fieldType === "float") && !fieldItem.isSlider
                    spacing: 8

                    Rectangle {
                        width: 34; height: 34; radius: 8
                        color: theme.surfaceElevated
                        border.color: theme.surfaceBorder
                        border.width: 1
                        MaterialIcon { anchors.centerIn: parent; icon: "remove"; size: 17; color: theme.textPrimary }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (!pluginApi) return;
                                var step = Number(modelData.step || 1);
                                var minV = modelData.min !== undefined ? Number(modelData.min) : -999999;
                                var maxV = modelData.max !== undefined ? Number(modelData.max) : 999999;
                                var next = Math.max(minV, Math.min(maxV, Number(fieldItem.currentValue || 0) - step));
                                if (fieldType === "int") next = Math.round(next);
                                pluginApi.settings.set(fieldKey, next);
                            }
                        }
                    }

                    Rectangle {
                        width: 110; height: 34; radius: 8
                        color: theme.surfaceElevated
                        border.color: numInput.activeFocus ? theme.surfaceBorderStrong : theme.surfaceBorder
                        border.width: 1
                        TextInput {
                            id: numInput
                            property bool dirtyNum: false
                            anchors.fill: parent
                            anchors.margins: 8
                            horizontalAlignment: TextInput.AlignHCenter
                            verticalAlignment: TextInput.AlignVCenter
                            color: theme.textPrimary
                            font.pixelSize: 13

                            function syncFromModel() {
                                var next = (fieldItem.currentValue !== undefined && fieldItem.currentValue !== null)
                                           ? String(fieldItem.currentValue) : "0";
                                if (text !== next) text = next;
                            }
                            function commitNum(finalizeDisplay) {
                                numDebounce.stop();
                                if (!pluginApi) return;
                                var trimmed = text.trim();
                                var parsed = trimmed.length > 0 ? Number(trimmed) : NaN;
                                if (isNaN(parsed)) {
                                    if (finalizeDisplay) {
                                        dirtyNum = false;
                                        syncFromModel();
                                    }
                                    return;
                                }
                                if (modelData.min !== undefined) parsed = Math.max(Number(modelData.min), parsed);
                                if (modelData.max !== undefined) parsed = Math.min(Number(modelData.max), parsed);
                                if (fieldType === "int") parsed = Math.round(parsed);
                                if (!finalizeDisplay && trimmed !== String(parsed)) {
                                    return;
                                }
                                dirtyNum = false;
                                pluginApi.settings.set(fieldKey, parsed);
                                if (finalizeDisplay) text = String(parsed);
                            }

                            Timer {
                                id: numDebounce
                                interval: 350
                                repeat: false
                                onTriggered: if (numInput.dirtyNum) numInput.commitNum(false)
                            }

                            Connections {
                                target: fieldItem
                                function onCurrentValueChanged() {
                                    if (!numInput.activeFocus && !numInput.dirtyNum) {
                                        numInput.syncFromModel();
                                    }
                                }
                            }

                            Component.onCompleted: syncFromModel()
                            Component.onDestruction: if (dirtyNum) commitNum(true)
                            onTextEdited: {
                                dirtyNum = true;
                                numDebounce.restart();
                            }
                            onEditingFinished: commitNum(true)
                            onActiveFocusChanged: if (!activeFocus && dirtyNum) commitNum(true)
                        }
                    }

                    Rectangle {
                        width: 34; height: 34; radius: 8
                        color: theme.surfaceElevated
                        border.color: theme.surfaceBorder
                        border.width: 1
                        MaterialIcon { anchors.centerIn: parent; icon: "add"; size: 17; color: theme.textPrimary }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (!pluginApi) return;
                                var step = Number(modelData.step || 1);
                                var minV = modelData.min !== undefined ? Number(modelData.min) : -999999;
                                var maxV = modelData.max !== undefined ? Number(modelData.max) : 999999;
                                var next = Math.max(minV, Math.min(maxV, Number(fieldItem.currentValue || 0) + step));
                                if (fieldType === "int") next = Math.round(next);
                                pluginApi.settings.set(fieldKey, next);
                            }
                        }
                    }
                }

                RowLayout {
                    id: sliderRow
                    visible: fieldItem.isSlider
                    Layout.fillWidth: true
                    spacing: 12

                    readonly property real minVal: modelData.min !== undefined ? Number(modelData.min) : 0
                    readonly property real maxVal: modelData.max !== undefined ? Number(modelData.max) : 100
                    readonly property real stepVal: modelData.step !== undefined ? Math.max(0.0001, Number(modelData.step)) : (fieldType === "int" ? 1 : 0.05)
                    readonly property real curNum: {
                        var raw = (fieldItem.currentValue !== undefined && fieldItem.currentValue !== null)
                                  ? Number(fieldItem.currentValue)
                                  : Number(modelData.default || minVal);
                        return isNaN(raw) ? minVal : Math.max(minVal, Math.min(maxVal, raw));
                    }
                    readonly property real ratio: (maxVal > minVal)
                        ? Math.max(0.0, Math.min(1.0, (curNum - minVal) / (maxVal - minVal)))
                        : 0.0

                    function setSnappedValue(rawVal) {
                        if (!pluginApi) return;
                        var snapped = minVal + Math.round((rawVal - minVal) / stepVal) * stepVal;
                        var clamped = Math.max(minVal, Math.min(maxVal, snapped));
                        var out = (fieldType === "int") ? Math.round(clamped) : Math.round(clamped * 1000) / 1000;
                        pluginApi.settings.set(fieldKey, out);
                    }

                    Item {
                        id: sliderControl
                        objectName: "pluginSlider_" + fieldItem.fieldKey
                        Layout.fillWidth: true
                        height: 24
                        activeFocusOnTab: fieldItem.isSlider
                        Keys.onLeftPressed: sliderRow.setSnappedValue(sliderRow.curNum - sliderRow.stepVal)
                        Keys.onRightPressed: sliderRow.setSnappedValue(sliderRow.curNum + sliderRow.stepVal)

                        function updateFromMouseX(mx) {
                            var r = Math.max(0.0, Math.min(1.0, mx / Math.max(1, width)));
                            sliderRow.setSnappedValue(sliderRow.minVal + r * (sliderRow.maxVal - sliderRow.minVal));
                        }

                        Rectangle {
                            id: sliderTrack
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            height: 5
                            radius: 2.5
                            color: theme.surfaceElevated
                            border.color: sliderControl.activeFocus ? "#FFFFFF" : "transparent"
                            border.width: sliderControl.activeFocus ? 1 : 0

                            Rectangle {
                                height: parent.height
                                radius: 2.5
                                width: parent.width * sliderRow.ratio
                                color: theme.accent
                            }
                        }

                        Rectangle {
                            width: 14
                            height: 14
                            radius: 7
                            anchors.verticalCenter: sliderTrack.verticalCenter
                            x: Math.max(0, Math.min(sliderControl.width - width,
                                                    sliderRow.ratio * sliderControl.width - width / 2))
                            color: theme.primaryCtaBg
                            border.color: sliderControl.activeFocus ? theme.accent : theme.surfaceBorder
                            border.width: 1
                        }

                        MouseArea {
                            anchors.fill: parent
                            preventStealing: true
                            cursorShape: Qt.PointingHandCursor
                            onPressed: function(m) {
                                sliderControl.forceActiveFocus();
                                sliderControl.updateFromMouseX(m.x);
                            }
                            onPositionChanged: function(m) {
                                if (pressed) sliderControl.updateFromMouseX(m.x);
                            }
                        }
                    }

                    Text {
                        Layout.preferredWidth: 52
                        horizontalAlignment: Text.AlignRight
                        text: {
                            var numStr = (fieldType === "int")
                                ? String(Math.round(sliderRow.curNum))
                                : String(Math.round(sliderRow.curNum * 100) / 100);
                            return numStr + String(modelData.unit || "");
                        }
                        textFormat: Text.PlainText
                        color: theme.textSecondary
                        font.family: theme.fontFamilyBody
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                }

                RowLayout {
                    visible: fieldType === "file" || fieldType === "directory"
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        Layout.fillWidth: true
                        height: 38
                        radius: 10
                        color: theme.surfaceElevated
                        border.color: theme.surfaceBorder
                        border.width: 1
                        Text {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            verticalAlignment: Text.AlignVCenter
                            text: String(fieldItem.currentValue || "") || "Default"
                            textFormat: Text.PlainText
                            color: fieldItem.currentValue ? theme.textPrimary : theme.textMuted
                            font.pixelSize: 12
                            elide: Text.ElideMiddle
                        }
                    }

                    Rectangle {
                        implicitWidth: 88
                        height: 38
                        radius: 10
                        color: theme.surfaceElevated
                        border.color: theme.surfaceBorderStrong
                        border.width: 1
                        Text {
                            anchors.centerIn: parent
                            text: "Browse..."
                            textFormat: Text.PlainText
                            color: theme.textPrimary
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (fieldType === "file" && fileDlgLoader.item) fileDlgLoader.item.open();
                                else if (dirDlgLoader.item) dirDlgLoader.item.open();
                            }
                        }
                    }
                }

                ColumnLayout {
                    visible: fieldType === "select"
                    Layout.fillWidth: true
                    spacing: 6

                    Rectangle {
                        id: selectTrigger
                        Layout.fillWidth: true
                        height: 38
                        radius: 10
                        color: theme.surfaceElevated
                        border.color: fieldItem.selectOpen ? theme.surfaceBorderStrong : theme.surfaceBorder
                        border.width: 1
                        activeFocusOnTab: fieldType === "select"
                        onActiveFocusChanged: if (!activeFocus) fieldItem.selectOpen = false

                        Text {
                            anchors.left: parent.left
                            anchors.leftMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            text: {
                                var opts = modelData.options || [];
                                for (var i = 0; i < opts.length; ++i) {
                                    if (opts[i].value === fieldItem.currentValue) return opts[i].label || String(opts[i].value);
                                }
                                return String(fieldItem.currentValue || "Select...");
                            }
                            textFormat: Text.PlainText
                            color: theme.textPrimary
                            font.pixelSize: 13
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                fieldItem.selectOpen = !fieldItem.selectOpen;
                                if (fieldItem.selectOpen) selectTrigger.forceActiveFocus();
                            }
                        }
                    }

                    Rectangle {
                        opacity: fieldItem.selectOpen ? 1.0 : 0.0
                        visible: opacity > 0.01
                        Layout.fillWidth: true
                        implicitHeight: selCol.implicitHeight + 12
                        radius: 10
                        color: theme.surfaceMenu
                        border.color: theme.surfaceBorder
                        border.width: 1
                        Behavior on opacity {
                            NumberAnimation {
                                duration: theme.animFast
                                easing.type: Easing.BezierSpline
                                easing.bezierCurve: theme.curveEnter
                            }
                        }

                        ColumnLayout {
                            id: selCol
                            anchors.fill: parent
                            anchors.margins: 6
                            spacing: 2

                            Repeater {
                                model: modelData.options || []
                                delegate: Rectangle {
                                    required property var modelData
                                    readonly property bool isSel: modelData.value === fieldItem.currentValue
                                    Layout.fillWidth: true
                                    height: 32
                                    radius: 6
                                    color: isSel ? theme.surfaceActiveRow : "transparent"

                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.left: parent.left
                                        anchors.leftMargin: 10
                                        text: modelData.label || String(modelData.value)
                                        textFormat: Text.PlainText
                                        color: theme.textPrimary
                                        font.pixelSize: 13
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (pluginApi) pluginApi.settings.set(fieldKey, modelData.value);
                                            fieldItem.selectOpen = false;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                RowLayout {
                    visible: fieldType === "keybind"
                    spacing: 8

                    Rectangle {
                        id: keyRecBox
                        readonly property bool isKeyRecorder: fieldItem.recordingKey
                        implicitWidth: Math.max(150, keyLbl.implicitWidth + 28)
                        height: 36
                        radius: 10
                        color: fieldItem.recordingKey ? theme.surfaceActiveRow : theme.surfaceElevated
                        border.color: fieldItem.recordingKey
                                      ? theme.accent
                                      : (fieldItem.keyConflicts.length > 0 ? "#F5B942" : theme.surfaceBorder)
                        border.width: 1
                        focus: fieldItem.recordingKey
                        onActiveFocusChanged: if (!activeFocus) fieldItem.recordingKey = false

                        Text {
                            id: keyLbl
                            anchors.centerIn: parent
                            text: fieldItem.recordingKey
                                  ? "Press shortcut..."
                                  : (fieldItem.currentValue
                                     ? (pluginManager ? pluginManager.formatDisplayKey(String(fieldItem.currentValue)) : String(fieldItem.currentValue))
                                     : "Unbound")
                            textFormat: Text.PlainText
                            color: theme.textPrimary
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }

                        Keys.onPressed: function(event) {
                            if (!fieldItem.recordingKey) return;
                            event.accepted = true;
                            if (event.key === Qt.Key_Escape) {
                                fieldItem.recordingKey = false;
                                return;
                            }
                            if (pluginManager) {
                                var seq = pluginManager.formatKeySequence(event.key, event.modifiers);
                                if (seq.length > 0 && pluginApi) {
                                    pluginApi.settings.set(fieldKey, seq);
                                    fieldItem.recordingKey = false;
                                }
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                fieldItem.recordingKey = !fieldItem.recordingKey;
                                if (fieldItem.recordingKey) keyRecBox.forceActiveFocus();
                            }
                        }
                    }

                    Rectangle {
                        visible: Boolean(fieldItem.currentValue)
                        implicitWidth: 64
                        height: 36
                        radius: 10
                        color: theme.surfaceElevated
                        border.color: theme.surfaceBorder
                        border.width: 1
                        Text {
                            anchors.centerIn: parent
                            text: "Clear"
                            textFormat: Text.PlainText
                            color: theme.textSecondary
                            font.pixelSize: 12
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                fieldItem.recordingKey = false;
                                if (pluginApi) pluginApi.settings.set(fieldKey, "");
                            }
                        }
                    }
                }

                RowLayout {
                    visible: fieldType === "keybind" && fieldItem.keyConflicts.length > 0
                    Layout.fillWidth: true
                    spacing: 6
                    MaterialIcon {
                        icon: "warning"
                        size: 14
                        color: "#F5B942"
                    }
                    Text {
                        Layout.fillWidth: true
                        text: fieldItem.keyConflicts.length > 0 ? String(fieldItem.keyConflicts[0].summary || "") : ""
                        textFormat: Text.PlainText
                        color: "#F5B942"
                        font.family: theme.fontFamilyBody
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }
    }
}
