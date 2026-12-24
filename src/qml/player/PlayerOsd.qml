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
    property string activePopup: "" // "" | "audio" | "sub" | "speed" | "menu"
    property var sidebars: []
    property string activeSidebarId: ""

    readonly property bool compactLayout: root.width < 680
    readonly property bool keepOsdOpen: activePopup.length > 0 || scrubbing || bottomHover.hovered || topHover.hovered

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

    FileDialog {
        id: extSubDialog
        title: "Load External Subtitle"
        nameFilters: ["Subtitles (*.srt *.ass *.ssa *.vtt *.sub)", "All files (*)"]
        onAccepted: {
            var p = selectedFile.toString().replace("file://", "");
            if (p.length > 0 && player) player.addExternalSubtitle(p);
        }
    }

    onOsdVisibleChanged: {
        if (!osdVisible) activePopup = "";
    }

    // Center minimal loading/buffering indicator (smooth Apple scale + fade)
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

    // Minimal Borderless Top Gradient Header (slides subtly from top)
    Item {
        id: topBar
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 92
        opacity: root.osdVisible ? 1.0 : 0.0
        visible: opacity > 0.01

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animMedium
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }
        transform: Translate {
            y: root.osdVisible ? 0 : -14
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
            anchors.topMargin: 16
            anchors.leftMargin: 20
            anchors.rightMargin: 20
            spacing: 10

            // Borderless Back button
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

            // Borderless Fullscreen Material button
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

            // Top-right Material Burger Menu button (hosts plugin sidebars such as Syncplay)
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

    // Top-right Burger Dropdown Menu (Plugin Panels / Syncplay)
    Rectangle {
        id: burgerMenu
        readonly property bool shown: root.osdVisible && root.activePopup === "menu"
        opacity: shown ? 1.0 : 0.0
        visible: opacity > 0.01
        anchors.top: topBar.top
        anchors.topMargin: 56
        anchors.right: parent.right
        anchors.rightMargin: 20
        width: Math.min(240, Math.max(170, root.width - 40))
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

    // Track / Speed Popover Menu
    Rectangle {
        id: trackPopover
        readonly property bool shown: root.osdVisible && (root.activePopup === "audio" || root.activePopup === "sub" || root.activePopup === "speed")
        opacity: shown ? 1.0 : 0.0
        visible: opacity > 0.01
        anchors.right: parent.right
        anchors.rightMargin: 24
        anchors.bottom: bottomDock.top
        anchors.bottomMargin: 8
        width: Math.min(270, Math.max(180, root.width - 48))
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
                    text: root.activePopup === "audio"
                          ? "Audio Tracks"
                          : (root.activePopup === "sub" ? "Subtitles" : "Playback Speed")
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
                            player.setSubtitleTrack(0);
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
                                if (root.activePopup === "audio") {
                                    player.setAudioTrack(modelData.id);
                                } else {
                                    player.setSubVisible(true);
                                    player.setSubtitleTrack(modelData.id);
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

                Repeater {
                    model: root.activePopup === "speed" ? [0.5, 0.75, 1.0, 1.25, 1.5, 2.0] : []
                    delegate: Rectangle {
                        required property real modelData
                        readonly property bool selected: player && Math.abs(player.speed - modelData) < 0.01
                        Layout.fillWidth: true
                        implicitHeight: 32
                        radius: 8
                        color: selected ? "#26FFFFFF"
                                        : (spdHover.containsMouse ? "#16FFFFFF" : "transparent")

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            text: modelData + "x"
                            textFormat: Text.PlainText
                            color: theme.textPrimary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: 13
                        }
                        MouseArea {
                            id: spdHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                player.setSpeed(modelData);
                                root.activePopup = "";
                            }
                        }
                    }
                }
            }
        }
    }

    // Floating Next Episode Pill
    Rectangle {
        opacity: root.nextEpisodeReady ? 1.0 : 0.0
        visible: opacity > 0.01
        anchors.right: parent.right
        anchors.rightMargin: 24
        anchors.bottom: bottomDock.top
        anchors.bottomMargin: trackPopover.shown ? (trackPopover.height + 16) : 12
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
            anchors.centerIn: parent
            spacing: 8
            Text {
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

    // Minimal Borderless Bottom Gradient Dock (slides subtly from bottom)
    Item {
        id: bottomDock
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        implicitHeight: dockCol.implicitHeight + 34
        opacity: root.osdVisible ? 1.0 : 0.0
        visible: opacity > 0.01

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animMedium
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }
        transform: Translate {
            y: root.osdVisible ? 0 : 14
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

            // Clean Continuous Progress Bar + Dot with Faint Glow
            Item {
                id: seekArea
                Layout.fillWidth: true
                height: 26

                readonly property real durationSec: player ? Math.max(0.0, player.duration) : 0.0
                readonly property real positionSec: player ? Math.max(0.0, player.position) : 0.0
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

                    Rectangle {
                        height: parent.height
                        width: parent.width * seekArea.progressRatio
                        radius: height / 2
                        color: theme.osdAccent
                    }
                }

                // Faint soft glow behind the dot
                Item {
                    anchors.verticalCenter: seekTrack.verticalCenter
                    x: Math.max(0, Math.min(seekArea.width, seekArea.dotCenterX)) - width / 2
                    width: 28
                    height: 28

                    Rectangle {
                        anchors.centerIn: parent
                        width: 28
                        height: 28
                        radius: 14
                        color: theme.osdAccent
                        opacity: (seekMouse.containsMouse || root.scrubbing) ? 0.16 : 0.10
                    }

                    Rectangle {
                        anchors.centerIn: parent
                        width: 18
                        height: 18
                        radius: 9
                        color: theme.osdAccent
                        opacity: (seekMouse.containsMouse || root.scrubbing) ? 0.28 : 0.18
                    }

                    Rectangle {
                        anchors.centerIn: parent
                        width: (seekMouse.containsMouse || root.scrubbing) ? 13 : 10
                        height: width
                        radius: width / 2
                        color: theme.osdAccent
                        Behavior on width {
                            NumberAnimation {
                                duration: theme.animFast
                                easing.type: Easing.BezierSpline
                                easing.bezierCurve: theme.curveMicro
                            }
                        }
                    }
                }

                // Hover timestamp (+ chapter name) tooltip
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
                        if (root.scrubbing && seekArea.durationSec > 0) {
                            player.seek(root.scrubRatio * seekArea.durationSec);
                        }
                        root.scrubbing = false;
                    }
                }
            }

            // Borderless Material Controls Row
            RowLayout {
                Layout.fillWidth: true
                spacing: root.compactLayout ? 2 : 8
                clip: true

                // Play / Pause Material button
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

                // replay_10 / forward_10 Material buttons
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

                // Material Volume Mute toggle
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

                // Inline volume slider (collapses on narrow tiled windows)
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
                            width: player ? parent.width * Math.min(1.0, player.volume / 100.0) : parent.width
                            radius: 1.5
                            color: theme.osdAccent
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onPressed: function(mouse) {
                            root.userInteracted();
                            if (player) player.setVolume(Math.max(0, Math.min(100, (mouse.x / width) * 100)));
                        }
                        onPositionChanged: function(mouse) {
                            if (pressed && player) {
                                player.setVolume(Math.max(0, Math.min(100, (mouse.x / width) * 100)));
                            }
                        }
                    }
                }

                // Elapsed / Total timestamp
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

                Item { Layout.fillWidth: true }

                // Aspect Ratio Material cycle button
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

                // Speed, Audio, Subtitles Material buttons
                Repeater {
                    model: [
                        { id: "speed", icon: "speed", label: player ? (player.speed.toFixed(2).replace(/\.00$/, "") + "x") : "1x" },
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
