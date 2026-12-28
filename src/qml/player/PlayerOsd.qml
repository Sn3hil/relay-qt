import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import "../theme"
import "../components"

Item {
    id: root
    ThemeTokens { id: fallbackTheme }
    property var theme: fallbackTheme
    property var player: null
    property var appController: null
    property string mediaTitle: ""
    property string mediaSubtitle: ""
    property bool osdVisible: true
    property bool isFullscreen: false
    property bool nextEpisodeReady: false
    property string nextEpisodeLabel: ""
    property bool loadingStream: false
    property bool scrubbing: false
    property real scrubRatio: 0.0
    property string activePopup: ""
    property var sidebars: []
    property string activeSidebarId: ""
    property bool modalOverlayActive: false
    readonly property bool seekHoverActive: seekMouse.containsMouse && seekArea.durationSec > 0
    readonly property real seekHoverRatio: seekArea.width > 0
        ? Math.max(0.0, Math.min(1.0, seekMouse.mouseX / seekArea.width))
        : 0.0
    readonly property real seekHoverSeconds: seekHoverRatio * seekArea.durationSec
    readonly property real seekHoverX: seekHoverActive
        ? seekArea.mapToItem(root, Math.max(0.0, Math.min(seekArea.width, seekMouse.mouseX)), 0).x
        : 0.0
    readonly property real seekHoverY: seekHoverActive
        ? seekArea.mapToItem(root, 0, seekTrack.y).y
        : 0.0
    property bool _hudArmed: false
    property string _hudIcon: ""
    property string _hudText: ""
    property real _hudRatio: -1.0
    property bool _hudShown: false

    readonly property bool compactLayout: root.width < 680
    readonly property bool macTitlebarOverlay: Qt.platform.os === "osx" && !root.isFullscreen
    readonly property bool keepOsdOpen: !modalOverlayActive && (activePopup.length > 0 || scrubbing || bottomHover.hovered || topHover.hovered)

    function showHudFeedback(iconName, labelText, ratioOpt) {
        if (!labelText || labelText.length === 0) return;
        _hudIcon = iconName || "";
        _hudText = labelText;
        _hudRatio = (ratioOpt !== undefined && ratioOpt !== null) ? Number(ratioOpt) : -1.0;
        _hudShown = true;
        hudFeedbackTimer.restart();
    }

    Timer {
        id: hudFeedbackTimer
        interval: 1400
        repeat: false
        onTriggered: root._hudShown = false
    }

    Connections {
        target: root.player
        ignoreUnknownSignals: true
        function onMediaLoaded() {
            root._hudArmed = true;
        }
        function onSpeedChanged() {
            if (!root._hudArmed || !root.visible || !root.player) return;
            var sText = root.player.speed.toFixed(2).replace(/\.?0+$/, "") + "x";
            root.showHudFeedback("speed", "Speed " + sText);
        }
        function onAspectRatioChanged() {
            if (!root._hudArmed || !root.visible || !root.player) return;
            root.showHudFeedback("aspect_ratio", "Aspect: " + root.player.aspectRatioLabel);
        }
        function onVolumeChanged() {
            if (!root._hudArmed || !root.visible || !root.player || root.modalOverlayActive) return;
            var vol = Math.round(root.player.volume);
            root.showHudFeedback(vol <= 0 ? "volume_off" : "volume_up",
                                 "Volume " + vol + "%",
                                 Math.max(0.0, Math.min(1.0, root.player.volume / 150.0)));
        }
        function onMutedChanged() {
            if (!root._hudArmed || !root.visible || !root.player || root.modalOverlayActive) return;
            root.showHudFeedback(root.player.muted ? "volume_off" : "volume_up",
                                 root.player.muted ? "Muted" : ("Volume " + Math.round(root.player.volume) + "%"),
                                 root.player.muted ? 0.0 : Math.max(0.0, Math.min(1.0, root.player.volume / 150.0)));
        }
    }

    signal userInteracted()
    signal closePlayerRequested()
    signal toggleFullscreenRequested()
    signal triggerNextEpisodeRequested()
    signal toggleSidebarRequested(string pluginId)

    anchors.fill: parent

    function chapterTitleAt(seconds) {
        if (!player || !player.chapters || player.chapters.length === 0) return "";
        var chTitle = "";
        for (var i = 0; i < player.chapters.length; ++i) {
            if (player.chapters[i].time <= seconds) {
                chTitle = player.chapters[i].title || "";
            } else {
                break;
            }
        }
        return chTitle;
    }

    function formatSigned(val) {
        var v = Math.round(val);
        return v > 0 ? ("+" + v) : String(v);
    }

    FileDialog {
        id: extSubDialog
        title: "Load External Subtitle"
        nameFilters: ["Subtitles (*.srt *.ass *.ssa *.vtt *.sub)", "All files (*)"]
        onAccepted: {
            var p = appController
                    ? appController.localPathFromUrl(selectedFile)
                    : decodeURIComponent(selectedFile.toString().replace(/^file:\/\//, ""));
            if (p.length > 0 && player) player.addExternalSubtitle(p);
        }
    }

    onOsdVisibleChanged: {
        if (!osdVisible) activePopup = "";
    }
    onModalOverlayActiveChanged: {
        if (modalOverlayActive) activePopup = "";
    }

    Rectangle {
        id: loadingPill
        readonly property bool shown: root.loadingStream || (Boolean(player) && player.buffering)
        opacity: shown ? 1.0 : 0.0
        visible: opacity > 0.01
        scale: shown ? 1.0 : 0.94
        anchors.centerIn: parent
        implicitWidth: loadRow.implicitWidth + 28
        implicitHeight: 38
        radius: 19
        color: "#B3000000"

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animMedium
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }
        Behavior on scale {
            NumberAnimation {
                duration: theme.animMedium
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveEnter
            }
        }

        RowLayout {
            id: loadRow
            anchors.centerIn: parent
            spacing: 10
            MaterialIcon {
                icon: "progress_activity"
                size: 18
                color: theme.osdAccent
                RotationAnimation on rotation {
                    running: loadingPill.shown
                    from: 0; to: 360; duration: 900; loops: Animation.Infinite
                }
            }
            Text {
                text: root.loadingStream ? "Resolving stream..." : "Buffering..."
                textFormat: Text.PlainText
                color: theme.osdText
                font.family: theme.fontFamilyBody
                font.pixelSize: theme.sp(13)
                font.weight: Font.DemiBold
            }
        }
    }

    Rectangle {
        id: hudFeedbackPill
        opacity: root._hudShown ? 1.0 : 0.0
        visible: opacity > 0.01
        scale: root._hudShown ? 1.0 : 0.94
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: topBar.shown ? (root.macTitlebarOverlay ? 96 : 74) : (root.macTitlebarOverlay ? 44 : 22)
        implicitWidth: Math.min(root.width - 48, hudCol.implicitWidth + 28)
        implicitHeight: hudCol.implicitHeight + 16
        radius: 18
        color: theme.osdBg
        border.color: "#2EFFFFFF"
        border.width: 1
        z: 35

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animFast
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }
        Behavior on scale {
            NumberAnimation {
                duration: theme.animFast
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveEnter
            }
        }

        ColumnLayout {
            id: hudCol
            anchors.centerIn: parent
            spacing: 6

            RowLayout {
                spacing: 8
                MaterialIcon {
                    visible: root._hudIcon.length > 0
                    icon: root._hudIcon
                    size: 18
                    color: theme.osdAccent
                }
                Text {
                    text: root._hudText
                    textFormat: Text.PlainText
                    color: theme.osdText
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(13)
                    font.weight: Font.DemiBold
                }
            }

            Rectangle {
                visible: root._hudRatio >= 0.0
                Layout.fillWidth: true
                implicitWidth: 110
                height: 3
                radius: 1.5
                color: "#38FFFFFF"

                Rectangle {
                    height: parent.height
                    width: parent.width * Math.max(0.0, Math.min(1.0, root._hudRatio))
                    radius: 1.5
                    color: theme.osdAccent
                }
            }
        }
    }

    Item {
        id: topBar
        readonly property bool shown: root.osdVisible && (!root.modalOverlayActive || topHover.hovered)
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: root.macTitlebarOverlay ? 108 : 92
        opacity: shown ? 1.0 : 0.0
        visible: opacity > 0.01

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animMedium
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }
        transform: Translate {
            y: topBar.shown ? 0 : -14
            Behavior on y {
                NumberAnimation {
                    duration: theme.animMedium
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveEnter
                }
            }
        }
        HoverHandler { id: topHover }

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#BF000000" }
                GradientStop { position: 1.0; color: "transparent" }
            }
        }

        RowLayout {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: root.macTitlebarOverlay ? 38 : 16
            anchors.leftMargin: 20
            anchors.rightMargin: 20
            spacing: 10

            Rectangle {
                implicitWidth: 36
                implicitHeight: 36
                radius: 18
                color: backOsdHover.containsMouse ? "#26FFFFFF" : "transparent"
                scale: backOsdHover.pressed ? 0.92 : 1.0
                Behavior on color { ColorAnimation { duration: theme.animFast } }
                Behavior on scale {
                    NumberAnimation {
                        duration: theme.animFast
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: theme.curveMicro
                    }
                }

                MaterialIcon {
                    anchors.centerIn: parent
                    icon: "arrow_back"
                    size: 20
                    color: theme.osdText
                }
                MouseArea {
                    id: backOsdHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.closePlayerRequested()
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 60
                spacing: 1

                Text {
                    Layout.fillWidth: true
                    text: root.mediaTitle
                    textFormat: Text.PlainText
                    color: theme.osdText
                    font.family: theme.fontFamilyHeading
                    font.pixelSize: theme.sp(16)
                    font.bold: true
                    elide: Text.ElideRight
                }

                Text {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: root.mediaSubtitle
                    textFormat: Text.PlainText
                    color: "#B8FFFFFF"
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(12)
                    elide: Text.ElideRight
                }
            }

            Rectangle {
                implicitWidth: 34
                implicitHeight: 34
                radius: 17
                color: fsHover.containsMouse ? "#26FFFFFF" : "transparent"
                scale: fsHover.pressed ? 0.92 : 1.0
                Behavior on color { ColorAnimation { duration: theme.animFast } }
                Behavior on scale {
                    NumberAnimation {
                        duration: theme.animFast
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: theme.curveMicro
                    }
                }

                MaterialIcon {
                    anchors.centerIn: parent
                    icon: root.isFullscreen ? "fullscreen_exit" : "fullscreen"
                    size: 20
                    color: theme.osdText
                }

                MouseArea {
                    id: fsHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        root.userInteracted();
                        root.toggleFullscreenRequested();
                    }
                }
            }

            Rectangle {
                implicitWidth: 34
                implicitHeight: 34
                radius: 17
                color: root.activePopup === "menu" ? "#33FFFFFF" : (burgerHover.containsMouse ? "#26FFFFFF" : "transparent")
                scale: burgerHover.pressed ? 0.92 : 1.0
                Behavior on color { ColorAnimation { duration: theme.animFast } }
                Behavior on scale {
                    NumberAnimation {
                        duration: theme.animFast
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: theme.curveMicro
                    }
                }

                MaterialIcon {
                    anchors.centerIn: parent
                    icon: "menu"
                    size: 20
                    color: theme.osdText
                }

                MouseArea {
                    id: burgerHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        root.userInteracted();
                        root.activePopup = (root.activePopup === "menu") ? "" : "menu";
                    }
                }
            }
        }
    }

    Rectangle {
        id: burgerMenu
        readonly property bool shown: root.osdVisible && root.activePopup === "menu"
        opacity: shown ? 1.0 : 0.0
        visible: opacity > 0.01
        anchors.top: topBar.top
        anchors.topMargin: root.macTitlebarOverlay ? 78 : 56
        anchors.right: parent.right
        anchors.rightMargin: 20
        width: Math.max(120, Math.min(240, root.width - 32))
        implicitHeight: burgerCol.implicitHeight + 16
        radius: 12
        color: "#E8141416"
        z: 40

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animFast
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }
        transform: Translate {
            y: burgerMenu.shown ? 0 : -10
            Behavior on y {
                NumberAnimation {
                    duration: theme.animFast
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveEnter
                }
            }
        }

        ColumnLayout {
            id: burgerCol
            anchors.fill: parent
            anchors.margins: 8
            spacing: 4

            Repeater {
                model: root.sidebars
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool active: root.activeSidebarId === modelData.pluginId
                    Layout.fillWidth: true
                    implicitHeight: 34
                    radius: 8
                    color: active ? "#26FFFFFF" : (menuItemHover.containsMouse ? "#16FFFFFF" : "transparent")
                    Behavior on color { ColorAnimation { duration: theme.animFast } }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 8

                        Text {
                            Layout.fillWidth: true
                            text: modelData.title
                            textFormat: Text.PlainText
                            color: active ? theme.textPrimary : theme.textSecondary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(13)
                            font.weight: active ? Font.DemiBold : Font.Normal
                            elide: Text.ElideRight
                        }

                        MaterialIcon {
                            visible: active
                            icon: "check"
                            size: 16
                            color: theme.osdAccent
                        }
                    }

                    MouseArea {
                        id: menuItemHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.userInteracted();
                            root.activePopup = "";
                            root.toggleSidebarRequested(modelData.pluginId);
                        }
                    }
                }
            }

            Text {
                visible: !root.sidebars || root.sidebars.length === 0
                Layout.fillWidth: true
                Layout.margins: 8
                text: "No active panel plugins"
                textFormat: Text.PlainText
                color: theme.textMuted
                font.family: theme.fontFamilyBody
                font.pixelSize: theme.sp(12)
            }
        }
    }

    component SettingSliderRow: Item {
        id: rowRoot
        property var sliderTheme: root.theme
        property string label: ""
        property real value: 0.0
        property real from: 0.0
        property real to: 100.0
        property real stepSize: 1.0
        property real defaultValue: 0.0
        property string displayText: ""
        property bool bipolar: false
        signal moved(real nextValue)

        readonly property bool modified: Math.abs(value - defaultValue) > (stepSize * 0.25)
        readonly property real range: Math.max(0.0001, to - from)
        readonly property real ratio: Math.max(0.0, Math.min(1.0, (value - from) / range))
        readonly property real defaultRatio: Math.max(0.0, Math.min(1.0, (defaultValue - from) / range))

        implicitHeight: 40

        RowLayout {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            spacing: 8

            Text {
                Layout.fillWidth: true
                text: rowRoot.label
                textFormat: Text.PlainText
                color: rowRoot.modified ? rowRoot.sliderTheme.textPrimary : rowRoot.sliderTheme.textSecondary
                font.family: rowRoot.sliderTheme.fontFamilyBody
                font.pixelSize: 12
                font.weight: rowRoot.modified ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onDoubleClicked: rowRoot.moved(rowRoot.defaultValue)
                }
            }

            Text {
                text: rowRoot.displayText
                textFormat: Text.PlainText
                color: rowRoot.modified ? rowRoot.sliderTheme.osdAccent : rowRoot.sliderTheme.textMuted
                font.family: rowRoot.sliderTheme.fontFamilyBody
                font.pixelSize: 12
                font.weight: Font.DemiBold

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onDoubleClicked: rowRoot.moved(rowRoot.defaultValue)
                }
            }
        }

        Item {
            id: sliderHit
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 20

            function updateFromX(mouseX) {
                var r = Math.max(0.0, Math.min(1.0, mouseX / Math.max(1, width)));
                var raw = rowRoot.from + r * rowRoot.range;
                var stepped = rowRoot.stepSize > 0
                    ? Math.round(raw / rowRoot.stepSize) * rowRoot.stepSize
                    : raw;
                var clamped = Math.max(rowRoot.from, Math.min(rowRoot.to, stepped));
                rowRoot.moved(clamped);
            }

            Rectangle {
                id: sTrack
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.right: parent.right
                height: (sMouse.containsMouse || sMouse.pressed) ? 5 : 4
                radius: height / 2
                color: "#38FFFFFF"

                Behavior on height {
                    NumberAnimation {
                        duration: rowRoot.sliderTheme.animFast
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: rowRoot.sliderTheme.curveMicro
                    }
                }

                Rectangle {
                    visible: rowRoot.bipolar
                    x: Math.round(parent.width * rowRoot.defaultRatio) - 1
                    anchors.verticalCenter: parent.verticalCenter
                    width: 2
                    height: 8
                    radius: 1
                    color: "#55FFFFFF"
                }

                Rectangle {
                    height: parent.height
                    x: rowRoot.bipolar ? parent.width * Math.min(rowRoot.defaultRatio, rowRoot.ratio) : 0
                    width: rowRoot.bipolar
                           ? parent.width * Math.abs(rowRoot.ratio - rowRoot.defaultRatio)
                           : parent.width * rowRoot.ratio
                    radius: height / 2
                    color: rowRoot.sliderTheme.osdAccent
                }
            }

            Item {
                anchors.verticalCenter: sTrack.verticalCenter
                x: Math.max(0, Math.min(sliderHit.width, sliderHit.width * rowRoot.ratio)) - width / 2
                width: 20
                height: 20

                Rectangle {
                    anchors.centerIn: parent
                    width: 18
                    height: 18
                    radius: 9
                    color: rowRoot.sliderTheme.osdAccent
                    opacity: (sMouse.containsMouse || sMouse.pressed) ? 0.24 : 0.0
                }

                Rectangle {
                    anchors.centerIn: parent
                    width: (sMouse.containsMouse || sMouse.pressed) ? 14 : 11
                    height: width
                    radius: width / 2
                    color: rowRoot.sliderTheme.osdAccent

                    Behavior on width {
                        NumberAnimation {
                            duration: rowRoot.sliderTheme.animFast
                            easing.type: Easing.BezierSpline
                            easing.bezierCurve: rowRoot.sliderTheme.curveMicro
                        }
                    }
                }
            }

            MouseArea {
                id: sMouse
                anchors.fill: parent
                hoverEnabled: true
                preventStealing: true
                cursorShape: Qt.PointingHandCursor
                onPressed: function(mouse) { sliderHit.updateFromX(mouse.x); }
                onPositionChanged: function(mouse) {
                    if (pressed) sliderHit.updateFromX(mouse.x);
                }
                onDoubleClicked: rowRoot.moved(rowRoot.defaultValue)
            }
        }
    }

    Rectangle {
        id: trackPopover
        readonly property bool shown: root.osdVisible && (root.activePopup === "audio" || root.activePopup === "sub")
        opacity: shown ? 1.0 : 0.0
        visible: opacity > 0.01
        anchors.right: parent.right
        anchors.rightMargin: 24
        anchors.bottom: bottomDock.top
        anchors.bottomMargin: 8
        width: Math.max(120, Math.min(270, root.width - 32))
        implicitHeight: Math.min(280, popCol.implicitHeight + 20)
        radius: 12
        color: "#E8141416"

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animFast
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }
        transform: Translate {
            y: trackPopover.shown ? 0 : 10
            Behavior on y {
                NumberAnimation {
                    duration: theme.animFast
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveEnter
                }
            }
        }

        Flickable {
            anchors.fill: parent
            anchors.margins: 10
            contentHeight: popCol.implicitHeight
            clip: true

            ColumnLayout {
                id: popCol
                width: parent.width
                spacing: 2

                Text {
                    text: root.activePopup === "audio" ? "Audio Tracks" : "Subtitles"
                    textFormat: Text.PlainText
                    color: theme.textMuted
                    font.family: theme.fontFamilyBody
                    font.pixelSize: 11
                    font.bold: true
                    Layout.leftMargin: 8
                    Layout.bottomMargin: 4
                }

                Rectangle {
                    visible: root.activePopup === "sub"
                    Layout.fillWidth: true
                    implicitHeight: 32
                    radius: 8
                    color: (player && (!player.subVisible || player.activeSubtitleTrack <= 0))
                           ? "#26FFFFFF" : "transparent"

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.leftMargin: 10
                        text: "Off"
                        textFormat: Text.PlainText
                        color: theme.textPrimary
                        font.family: theme.fontFamilyBody
                        font.pixelSize: 13
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (player) player.setSubtitleTrack(0);
                            root.activePopup = "";
                        }
                    }
                }

                Repeater {
                    model: root.activePopup === "audio"
                           ? (player ? player.audioTracks : [])
                           : (root.activePopup === "sub" ? (player ? player.subtitleTracks : []) : [])
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool selected: modelData.selected === true
                        Layout.fillWidth: true
                        implicitHeight: 32
                        radius: 8
                        color: selected ? "#26FFFFFF"
                                        : (trkHover.containsMouse ? "#16FFFFFF" : "transparent")

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            Text {
                                Layout.fillWidth: true
                                text: modelData.label || ("Track " + modelData.id)
                                textFormat: Text.PlainText
                                color: selected ? theme.textPrimary : theme.textSecondary
                                font.family: theme.fontFamilyBody
                                font.pixelSize: 13
                                elide: Text.ElideRight
                            }
                            MaterialIcon {
                                visible: selected
                                icon: "check"
                                size: 15
                                color: theme.osdAccent
                            }
                        }

                        MouseArea {
                            id: trkHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (player) {
                                    if (root.activePopup === "audio") {
                                        player.setAudioTrack(modelData.id);
                                    } else {
                                        player.setSubVisible(true);
                                        player.setSubtitleTrack(modelData.id);
                                    }
                                }
                                root.activePopup = "";
                            }
                        }
                    }
                }

                Rectangle {
                    visible: root.activePopup === "sub"
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    implicitHeight: 32
                    radius: 8
                    color: extSubHover.containsMouse ? "#20FFFFFF" : "transparent"

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.leftMargin: 10
                        text: "+ Load Subtitle File..."
                        textFormat: Text.PlainText
                        color: theme.textSecondary
                        font.family: theme.fontFamilyBody
                        font.pixelSize: 12
                    }
                    MouseArea {
                        id: extSubHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.activePopup = "";
                            extSubDialog.open();
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        id: settingsPopover
        readonly property bool shown: root.osdVisible && root.activePopup === "settings"
        opacity: shown ? 1.0 : 0.0
        visible: opacity > 0.01
        anchors.right: parent.right
        anchors.rightMargin: 24
        anchors.bottom: bottomDock.top
        anchors.bottomMargin: 8
        width: Math.max(120, Math.min(316, root.width - 32))
        implicitHeight: Math.min(
            Math.max(180, root.height - (root.macTitlebarOverlay ? 210 : 185)),
            settingsCol.implicitHeight + 24)
        radius: 12
        color: "#E8141416"

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animFast
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }
        transform: Translate {
            y: settingsPopover.shown ? 0 : 10
            Behavior on y {
                NumberAnimation {
                    duration: theme.animFast
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveEnter
                }
            }
        }

        Flickable {
            anchors.fill: parent
            anchors.margins: 12
            contentHeight: settingsCol.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            ColumnLayout {
                id: settingsCol
                width: parent.width
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    Layout.bottomMargin: 2

                    Text {
                        Layout.fillWidth: true
                        text: "PLAYER SETTINGS"
                        textFormat: Text.PlainText
                        color: theme.textMuted
                        font.family: theme.fontFamilyBody
                        font.pixelSize: 11
                        font.bold: true
                    }

                    Rectangle {
                        implicitWidth: resetTxt.implicitWidth + 14
                        implicitHeight: 22
                        radius: 11
                        color: resetHover.containsMouse ? "#28FFFFFF" : "#18FFFFFF"
                        Behavior on color { ColorAnimation { duration: theme.animFast } }

                        Text {
                            id: resetTxt
                            anchors.centerIn: parent
                            text: "Reset"
                            textFormat: Text.PlainText
                            color: theme.textSecondary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            id: resetHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.userInteracted();
                                if (player) player.resetVideoAdjustments();
                            }
                        }
                    }
                }

                SettingSliderRow {
                    Layout.fillWidth: true
                    label: "Speed"
                    from: 0.25
                    to: 4.0
                    stepSize: 0.05
                    defaultValue: 1.0
                    value: player ? player.speed : 1.0
                    displayText: (player ? player.speed : 1.0).toFixed(2).replace(/\.?0+$/, "") + "x"
                    onMoved: function(v) {
                        root.userInteracted();
                        if (player) player.setSpeed(v);
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: 2
                    Layout.bottomMargin: 2
                    height: 1
                    color: "#1FFFFFFF"
                }

                Text {
                    text: "VIDEO"
                    textFormat: Text.PlainText
                    color: theme.textMuted
                    font.family: theme.fontFamilyBody
                    font.pixelSize: 10
                    font.bold: true
                }

                SettingSliderRow {
                    Layout.fillWidth: true
                    label: "Brightness"
                    from: -100
                    to: 100
                    stepSize: 1
                    defaultValue: 0
                    bipolar: true
                    value: player ? player.brightness : 0
                    displayText: root.formatSigned(player ? player.brightness : 0)
                    onMoved: function(v) {
                        root.userInteracted();
                        if (player) player.setBrightness(v);
                    }
                }

                SettingSliderRow {
                    Layout.fillWidth: true
                    label: "Contrast"
                    from: -100
                    to: 100
                    stepSize: 1
                    defaultValue: 0
                    bipolar: true
                    value: player ? player.contrast : 0
                    displayText: root.formatSigned(player ? player.contrast : 0)
                    onMoved: function(v) {
                        root.userInteracted();
                        if (player) player.setContrast(v);
                    }
                }

                SettingSliderRow {
                    Layout.fillWidth: true
                    label: "Gamma"
                    from: -100
                    to: 100
                    stepSize: 1
                    defaultValue: 0
                    bipolar: true
                    value: player ? player.gamma : 0
                    displayText: root.formatSigned(player ? player.gamma : 0)
                    onMoved: function(v) {
                        root.userInteracted();
                        if (player) player.setGamma(v);
                    }
                }

                SettingSliderRow {
                    Layout.fillWidth: true
                    label: "Saturation"
                    from: -100
                    to: 100
                    stepSize: 1
                    defaultValue: 0
                    bipolar: true
                    value: player ? player.saturation : 0
                    displayText: root.formatSigned(player ? player.saturation : 0)
                    onMoved: function(v) {
                        root.userInteracted();
                        if (player) player.setSaturation(v);
                    }
                }

                SettingSliderRow {
                    Layout.fillWidth: true
                    label: "Hue"
                    from: -100
                    to: 100
                    stepSize: 1
                    defaultValue: 0
                    bipolar: true
                    value: player ? player.hue : 0
                    displayText: root.formatSigned(player ? player.hue : 0)
                    onMoved: function(v) {
                        root.userInteracted();
                        if (player) player.setHue(v);
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: 2
                    Layout.bottomMargin: 2
                    height: 1
                    color: "#1FFFFFFF"
                }

                Text {
                    text: "SUBTITLES & SYNC"
                    textFormat: Text.PlainText
                    color: theme.textMuted
                    font.family: theme.fontFamilyBody
                    font.pixelSize: 10
                    font.bold: true
                }

                SettingSliderRow {
                    Layout.fillWidth: true
                    label: "Subtitle Position"
                    from: 0
                    to: 150
                    stepSize: 1
                    defaultValue: 100
                    value: player ? player.subPos : 100
                    displayText: Math.round(player ? player.subPos : 100) + "%"
                    onMoved: function(v) {
                        root.userInteracted();
                        if (player) player.setSubPos(v);
                    }
                }

                SettingSliderRow {
                    Layout.fillWidth: true
                    label: "Audio Delay"
                    from: -5.0
                    to: 5.0
                    stepSize: 0.05
                    defaultValue: 0.0
                    bipolar: true
                    value: player ? player.audioDelay : 0.0
                    displayText: {
                        var v = player ? player.audioDelay : 0.0;
                        return (v > 0.004 ? "+" : "") + v.toFixed(2) + "s";
                    }
                    onMoved: function(v) {
                        root.userInteracted();
                        if (player) player.setAudioDelay(v);
                    }
                }

                SettingSliderRow {
                    Layout.fillWidth: true
                    label: "Subtitle Delay"
                    from: -5.0
                    to: 5.0
                    stepSize: 0.05
                    defaultValue: 0.0
                    bipolar: true
                    value: player ? player.subDelay : 0.0
                    displayText: {
                        var v = player ? player.subDelay : 0.0;
                        return (v > 0.004 ? "+" : "") + v.toFixed(2) + "s";
                    }
                    onMoved: function(v) {
                        root.userInteracted();
                        if (player) player.setSubtitleDelay(v);
                    }
                }
            }
        }
    }

    Rectangle {
        opacity: root.nextEpisodeReady ? 1.0 : 0.0
        visible: opacity > 0.01
        anchors.right: parent.right
        anchors.rightMargin: 24
        anchors.bottom: bottomDock.top
        anchors.bottomMargin: trackPopover.shown
                              ? (trackPopover.height + 16)
                              : (settingsPopover.shown ? (settingsPopover.height + 16) : 12)
        implicitWidth: Math.min(root.width - 48, nextEpRow.implicitWidth + 28)
        implicitHeight: 38
        radius: 19
        color: nextEpHover.containsMouse ? "#E8E8EE" : theme.primaryCtaBg

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animMedium
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveEnter
            }
        }

        RowLayout {
            id: nextEpRow
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            spacing: 8
            Text {
                Layout.fillWidth: true
                text: "Next: " + root.nextEpisodeLabel
                textFormat: Text.PlainText
                color: theme.primaryCtaFg
                font.family: theme.fontFamilyBody
                font.pixelSize: 13
                font.bold: true
                elide: Text.ElideRight
            }
            MaterialIcon {
                icon: "skip_next"
                size: 18
                color: theme.primaryCtaFg
            }
        }

        MouseArea {
            id: nextEpHover
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.triggerNextEpisodeRequested()
        }
    }

    Item {
        id: bottomDock
        readonly property bool shown: root.osdVisible && !root.modalOverlayActive
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        implicitHeight: dockCol.implicitHeight + 34
        opacity: shown ? 1.0 : 0.0
        visible: opacity > 0.01

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animMedium
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }
        transform: Translate {
            y: bottomDock.shown ? 0 : 14
            Behavior on y {
                NumberAnimation {
                    duration: theme.animMedium
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveEnter
                }
            }
        }
        HoverHandler { id: bottomHover }

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: "transparent" }
                GradientStop { position: 0.45; color: "#B8000000" }
                GradientStop { position: 1.0; color: "#EE000000" }
            }
        }

        ColumnLayout {
            id: dockCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 24
            anchors.rightMargin: 24
            anchors.bottomMargin: 18
            spacing: 10

            Item {
                id: seekArea
                Layout.fillWidth: true
                height: 26

                readonly property real durationSec: player ? Math.max(0.0, player.duration) : 0.0
                readonly property real positionSec: player ? Math.max(0.0, player.position) : 0.0
                readonly property real cachedSec: {
                    if (!player) return 0.0;
                    if (player.cachedDuration > 0.0) return player.cachedDuration;
                    if (player.cachedEndTime > positionSec) return player.cachedEndTime - positionSec;
                    return 0.0;
                }
                readonly property var cachedSegments: {
                    if (!player || durationSec <= 0) return [];
                    var ranges = player.cachedRanges || [];
                    if (ranges.length > 0) return ranges;
                    if (player.cachedEndTime > positionSec) {
                        return [{ start: positionSec, end: player.cachedEndTime }];
                    }
                    return [];
                }
                readonly property real progressRatio: root.scrubbing
                    ? root.scrubRatio
                    : (durationSec > 0 ? Math.max(0.0, Math.min(1.0, positionSec / durationSec)) : 0.0)
                readonly property real dotCenterX: progressRatio * seekArea.width

                Rectangle {
                    id: seekTrack
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: seekMouse.containsMouse || root.scrubbing ? 6 : 4
                    radius: height / 2
                    color: "#38FFFFFF"

                    Behavior on height {
                        NumberAnimation {
                            duration: theme.animFast
                            easing.type: Easing.BezierSpline
                            easing.bezierCurve: theme.curveMicro
                        }
                    }

                    Repeater {
                        model: seekArea.cachedSegments
                        delegate: Rectangle {
                            required property var modelData
                            readonly property real startRatio: seekArea.durationSec > 0
                                ? Math.max(0.0, Math.min(1.0, Number(modelData.start || 0) / seekArea.durationSec))
                                : 0.0
                            readonly property real endRatio: seekArea.durationSec > 0
                                ? Math.max(startRatio, Math.min(1.0, Number(modelData.end || 0) / seekArea.durationSec))
                                : 0.0
                            objectName: "seekCachedSegment"
                            x: parent.width * startRatio
                            width: Math.max(0, parent.width * (endRatio - startRatio))
                            height: parent.height
                            radius: height / 2
                            color: "#66FFFFFF"
                        }
                    }

                    Rectangle {
                        height: parent.height
                        width: parent.width * seekArea.progressRatio
                        radius: height / 2
                        color: theme.osdAccent
                    }
                }

                Rectangle {
                    objectName: "seekThumb"
                    anchors.verticalCenter: seekTrack.verticalCenter
                    x: Math.max(0, Math.min(seekArea.width, seekArea.dotCenterX)) - width / 2
                    width: 13
                    height: 13
                    radius: width / 2
                    color: theme.osdAccent
                    opacity: (seekMouse.containsMouse || root.scrubbing) ? 1.0 : 0.0
                    visible: opacity > 0.01

                    Behavior on opacity {
                        NumberAnimation {
                            duration: theme.animFast
                            easing.type: Easing.BezierSpline
                            easing.bezierCurve: theme.curveMicro
                        }
                    }
                }

                Rectangle {
                    visible: seekMouse.containsMouse && seekArea.durationSec > 0
                    anchors.bottom: seekTrack.top
                    anchors.bottomMargin: 10
                    x: Math.max(0, Math.min(seekArea.width - width, seekMouse.mouseX - width / 2))
                    implicitWidth: hoverTimeTxt.implicitWidth + 16
                    implicitHeight: 24
                    radius: 6
                    color: "#D9141416"

                    readonly property real hoverSeconds: seekArea.width > 0
                        ? Math.max(0, Math.min(1, seekMouse.mouseX / seekArea.width)) * seekArea.durationSec
                        : 0

                    Text {
                        id: hoverTimeTxt
                        anchors.centerIn: parent
                        text: {
                            var base = appController
                                ? appController.formatDuration(parent.hoverSeconds)
                                : "00:00";
                            var ch = root.chapterTitleAt(parent.hoverSeconds);
                            return ch.length > 0 ? (base + " · " + ch) : base;
                        }
                        textFormat: Text.PlainText
                        color: theme.osdText
                        font.family: theme.fontFamilyBody
                        font.pixelSize: 11
                    }
                }

                MouseArea {
                    id: seekMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    preventStealing: true
                    cursorShape: Qt.PointingHandCursor
                    onPressed: function(mouse) {
                        root.userInteracted();
                        root.scrubbing = true;
                        root.scrubRatio = Math.max(0.0, Math.min(1.0, mouse.x / Math.max(1, width)));
                    }
                    onPositionChanged: function(mouse) {
                        root.userInteracted();
                        if (root.scrubbing) {
                            root.scrubRatio = Math.max(0.0, Math.min(1.0, mouse.x / Math.max(1, width)));
                        }
                    }
                    onReleased: {
                        if (root.scrubbing && seekArea.durationSec > 0 && player) {
                            player.seek(root.scrubRatio * seekArea.durationSec);
                        }
                        root.scrubbing = false;
                    }
                    onCanceled: {
                        root.scrubbing = false;
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: root.compactLayout ? 2 : 8
                clip: true

                Rectangle {
                    implicitWidth: 34
                    implicitHeight: 34
                    radius: 17
                    color: playPauseHover.containsMouse ? "#24FFFFFF" : "transparent"
                    scale: playPauseHover.pressed ? 0.90 : 1.0
                    Behavior on color { ColorAnimation { duration: theme.animFast } }
                    Behavior on scale {
                        NumberAnimation {
                            duration: theme.animFast
                            easing.type: Easing.BezierSpline
                            easing.bezierCurve: theme.curveMicro
                        }
                    }

                    MaterialIcon {
                        anchors.centerIn: parent
                        icon: (Boolean(player) && player.paused) ? "play_arrow" : "pause"
                        size: 22
                        color: theme.osdText
                    }

                    MouseArea {
                        id: playPauseHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.userInteracted();
                            if (player) player.togglePause();
                        }
                    }
                }

                Repeater {
                    model: [
                        { icon: "replay_10", delta: -10 },
                        { icon: "forward_10", delta: 10 }
                    ]
                    delegate: Rectangle {
                        required property var modelData
                        implicitWidth: 32
                        height: 32
                        radius: 16
                        color: skipHover.containsMouse ? "#20FFFFFF" : "transparent"
                        scale: skipHover.pressed ? 0.90 : 1.0
                        Behavior on color { ColorAnimation { duration: theme.animFast } }
                        Behavior on scale {
                            NumberAnimation {
                                duration: theme.animFast
                                easing.type: Easing.BezierSpline
                                easing.bezierCurve: theme.curveMicro
                            }
                        }

                        MaterialIcon {
                            anchors.centerIn: parent
                            icon: modelData.icon
                            size: 20
                            color: "#E6FFFFFF"
                        }

                        MouseArea {
                            id: skipHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.userInteracted();
                                if (player) player.seekRelative(modelData.delta);
                            }
                        }
                    }
                }

                Rectangle {
                    implicitWidth: 32
                    implicitHeight: 32
                    radius: 16
                    color: muteHover.containsMouse ? "#20FFFFFF" : "transparent"
                    scale: muteHover.pressed ? 0.90 : 1.0
                    Behavior on color { ColorAnimation { duration: theme.animFast } }
                    Behavior on scale {
                        NumberAnimation {
                            duration: theme.animFast
                            easing.type: Easing.BezierSpline
                            easing.bezierCurve: theme.curveMicro
                        }
                    }

                    MaterialIcon {
                        anchors.centerIn: parent
                        icon: (Boolean(player) && (player.muted || player.volume <= 0)) ? "volume_off" : "volume_up"
                        size: 20
                        color: theme.osdText
                    }

                    MouseArea {
                        id: muteHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.userInteracted();
                            if (player) player.setMuted(!player.muted);
                        }
                    }
                }

                Item {
                    visible: !root.compactLayout
                    implicitWidth: 72
                    height: 24

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        height: 3
                        radius: 1.5
                        color: "#38FFFFFF"

                        Rectangle {
                            height: parent.height
                            width: player ? parent.width * Math.max(0.0, Math.min(1.0, player.volume / 150.0)) : (parent.width * (100.0 / 150.0))
                            radius: 1.5
                            color: theme.osdAccent
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        preventStealing: true
                        cursorShape: Qt.PointingHandCursor
                        onPressed: function(mouse) {
                            root.userInteracted();
                            if (player) player.setVolume(Math.max(0, Math.min(150, (mouse.x / Math.max(1, width)) * 150)));
                        }
                        onPositionChanged: function(mouse) {
                            if (pressed && player) {
                                player.setVolume(Math.max(0, Math.min(150, (mouse.x / Math.max(1, width)) * 150)));
                            }
                        }
                    }
                }

                Text {
                    visible: !root.compactLayout
                    text: player ? (player.muted ? "Muted" : (Math.round(player.volume) + "%")) : "100%"
                    textFormat: Text.PlainText
                    color: "#B8FFFFFF"
                    font.family: theme.fontFamilyBody
                    font.pixelSize: 11
                    Layout.preferredWidth: 36
                }

                Text {
                    text: (player && appController)
                          ? appController.formatDuration(root.scrubbing ? root.scrubRatio * player.duration : player.position) +
                            " / " + appController.formatDuration(player.duration)
                          : "00:00 / 00:00"
                    textFormat: Text.PlainText
                    color: "#D8FFFFFF"
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(12)
                    Layout.leftMargin: 4
                    elide: Text.ElideRight
                }

                Text {
                    objectName: "cachedDurationText"
                    visible: !root.compactLayout && Boolean(player && appController) && seekArea.cachedSec >= 0.5
                    text: appController ? ("Cached " + appController.formatDuration(seekArea.cachedSec)) : ""
                    textFormat: Text.PlainText
                    color: "#99FFFFFF"
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(11)
                    Layout.leftMargin: 10
                }

                Item { Layout.fillWidth: true }

                Rectangle {
                    id: arBtn
                    readonly property string arLabel: player ? player.aspectRatioLabel : "Auto"
                    implicitWidth: arRow.implicitWidth + (root.compactLayout ? 10 : 14)
                    height: 30
                    radius: 15
                    color: arHover.containsMouse ? "#20FFFFFF" : "transparent"
                    Behavior on color { ColorAnimation { duration: theme.animFast } }

                    RowLayout {
                        id: arRow
                        anchors.centerIn: parent
                        spacing: 4
                        MaterialIcon {
                            icon: "aspect_ratio"
                            size: 18
                            color: arBtn.arLabel === "Auto" ? theme.osdText : theme.osdAccent
                        }
                        Text {
                            visible: arBtn.arLabel !== "Auto" || !root.compactLayout
                            text: arBtn.arLabel === "Auto" ? "Aspect" : arBtn.arLabel
                            textFormat: Text.PlainText
                            color: arBtn.arLabel === "Auto" ? theme.osdText : theme.osdAccent
                            font.family: theme.fontFamilyBody
                            font.pixelSize: 12
                            font.weight: arBtn.arLabel === "Auto" ? Font.DemiBold : Font.Bold
                        }
                    }

                    MouseArea {
                        id: arHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.userInteracted();
                            if (player) player.cycleAspectRatio();
                        }
                    }
                }

                Repeater {
                    model: [
                        { id: "settings", icon: "tune", label: root.compactLayout ? "" : "Settings" },
                        { id: "audio", icon: "music_note", label: root.compactLayout ? "" : "Audio" },
                        { id: "sub", icon: "subtitles", label: root.compactLayout ? "" : "Subtitles" }
                    ]
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool active: root.activePopup === modelData.id
                        implicitWidth: optRow.implicitWidth + (root.compactLayout ? 10 : 14)
                        height: 30
                        radius: 15
                        color: active ? "#33FFFFFF" : (optHover.containsMouse ? "#20FFFFFF" : "transparent")
                        Behavior on color { ColorAnimation { duration: theme.animFast } }

                        RowLayout {
                            id: optRow
                            anchors.centerIn: parent
                            spacing: 4
                            MaterialIcon {
                                icon: modelData.icon
                                size: 18
                                color: theme.osdText
                            }
                            Text {
                                visible: modelData.label.length > 0
                                text: modelData.label
                                textFormat: Text.PlainText
                                color: theme.osdText
                                font.family: theme.fontFamilyBody
                                font.pixelSize: 12
                                font.weight: active ? Font.Bold : Font.DemiBold
                            }
                        }

                        MouseArea {
                            id: optHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.userInteracted();
                                root.activePopup = (root.activePopup === modelData.id) ? "" : modelData.id;
                            }
                        }
                    }
                }
            }
        }
    }
}
