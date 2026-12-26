import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import Relay.Player 1.0

Item {
    id: root
    required property var theme
    required property var mpvController
    required property var playbackCoordinator
    required property var appController
    required property var rootWindow
    property var themeManager: null
    property var pluginManager: null

    property bool osdVisible: true
    property string activeSidebarId: ""
    readonly property bool active: playbackCoordinator ? playbackCoordinator.active : false
    readonly property string customOsdSource: themeManager ? themeManager.customOsdUrl : ""

    signal exitRequested()

    anchors.fill: parent
    focus: active

    onActiveChanged: {
        if (active) {
            syncOsdTheme();
            forceActiveFocus();
            wakeOsd();
        } else {
            osdHideTimer.stop();
            singleClickTimer.stop();
            osdVisible = true;
            if (osdLoader.item) {
                if (osdLoader.item.hasOwnProperty("activePopup")) osdLoader.item.activePopup = "";
                if (osdLoader.item.hasOwnProperty("scrubbing")) osdLoader.item.scrubbing = false;
            }
            activeSidebarId = "";
        }
    }

    Component.onCompleted: syncOsdTheme()

    function syncOsdTheme() {
        if (!mpvController || !theme) return;
        var dpr = (rootWindow && rootWindow.screen && rootWindow.screen.devicePixelRatio)
                  ? rootWindow.screen.devicePixelRatio
                  : 1.0;
        var macTop = (Qt.platform.os === "osx" && rootWindow && rootWindow.visibility !== Window.FullScreen);
        var marginY = macTop ? 98 : 78;
        mpvController.applyOsdTheme(
            String(theme.fontFamilyBody || "sans-serif"),
            String(theme.osdText || "#FFFFFF"),
            String(theme.osdBg || "#E8141416"),
            theme.sp(14),
            20,
            marginY,
            dpr);
    }

    function wakeOsd() {
        osdVisible = true;
        osdHideTimer.restart();
    }

    function toggleFullscreen() {
        if (!rootWindow) return;
        if (rootWindow.visibility === Window.FullScreen) {
            rootWindow.showNormal();
        } else {
            rootWindow.showFullScreen();
        }
    }

    function toggleSidebar(pluginId) {
        activeSidebarId = (activeSidebarId === pluginId) ? "" : pluginId;
        if (activeSidebarId === "") forceActiveFocus();
    }

    function tryOpenOverlayQuickChat() {
        for (var i = 0; i < osdOverlayRepeater.count; ++i) {
            var ld = osdOverlayRepeater.itemAt(i);
            if (ld && ld.item && typeof ld.item.openQuickChat === "function") {
                if (ld.item.openQuickChat()) return true;
            }
        }
        return false;
    }

    function tryCloseOverlayQuickChat() {
        for (var i = 0; i < osdOverlayRepeater.count; ++i) {
            var ld = osdOverlayRepeater.itemAt(i);
            if (ld && ld.item && ld.item.quickChatOpen === true &&
                typeof ld.item.closeQuickChat === "function") {
                ld.item.closeQuickChat();
                return true;
            }
        }
        return false;
    }

    Timer {
        id: osdHideTimer
        interval: 3000
        repeat: false
        onTriggered: {
            if (!mpvController.paused && (!osdLoader.item || !osdLoader.item.keepOsdOpen)) {
                root.osdVisible = false;
            }
        }
    }

    Connections {
        target: mpvController
        function onPausedChanged() {
            if (mpvController.paused) {
                root.osdVisible = true;
                osdHideTimer.stop();
            } else {
                osdHideTimer.restart();
            }
        }
        function onVolumeChanged() {
            if (root.active) root.wakeOsd();
        }
        function onMutedChanged() {
            if (root.active) root.wakeOsd();
        }
        function onHandleChanged() {
            root.syncOsdTheme();
        }
    }

    Connections {
        target: root.theme
        function onUiScaleChanged() { root.syncOsdTheme(); }
        function onOsdTextChanged() { root.syncOsdTheme(); }
        function onOsdBgChanged() { root.syncOsdTheme(); }
        function onFontFamilyBodyChanged() { root.syncOsdTheme(); }
    }

    Connections {
        target: root.rootWindow
        function onVisibilityChanged() { root.syncOsdTheme(); }
        function onScreenChanged() { root.syncOsdTheme(); }
    }

    Connections {
        target: root.pluginManager
        function onSidebarVisibilityRequested(pluginId, mode) {
            if (mode === 1) root.activeSidebarId = pluginId;
            else if (mode === 0 && root.activeSidebarId === pluginId) root.activeSidebarId = "";
            else if (mode === -1) root.toggleSidebar(pluginId);
        }
        function onActivePluginsChanged() {
            if (root.activeSidebarId.length > 0 && root.pluginManager &&
                !root.pluginManager.isPluginEnabled(root.activeSidebarId)) {
                root.activeSidebarId = "";
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: "#000000"
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Loader {
                id: mpvSurfaceLoader
                anchors.fill: parent
                active: root.visible
                sourceComponent: MpvItem {
                    controller: root.mpvController
                }
            }

            Timer {
                id: singleClickTimer
                interval: 200
                repeat: false
                onTriggered: {
                    mpvController.togglePause();
                }
            }

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton
                cursorShape: root.osdVisible ? Qt.ArrowCursor : Qt.BlankCursor
                onPositionChanged: root.wakeOsd()
                onClicked: {
                    var closedQuickChat = root.tryCloseOverlayQuickChat();
                    root.forceActiveFocus();
                    root.wakeOsd();
                    if (closedQuickChat) {
                        return;
                    }
                    if (osdLoader.item && osdLoader.item.activePopup && osdLoader.item.activePopup.length > 0) {
                        osdLoader.item.activePopup = "";
                        return;
                    }
                    singleClickTimer.restart();
                }
                onDoubleClicked: {
                    singleClickTimer.stop();
                    root.toggleFullscreen();
                }
            }

            Item {
                visible: Qt.platform.os === "osx" && rootWindow && rootWindow.visibility !== Window.FullScreen
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 36

                DragHandler {
                    target: null
                    onActiveChanged: if (active && rootWindow) rootWindow.startSystemMove()
                }
            }

            Loader {
                id: osdLoader
                anchors.fill: parent
                active: root.visible
                source: root.customOsdSource.length > 0 ? root.customOsdSource : Qt.resolvedUrl("PlayerOsd.qml")

                onLoaded: {
                    if (!item) return;
                    item.theme = Qt.binding(function() { return root.theme; });
                    item.player = Qt.binding(function() { return root.mpvController; });
                    item.appController = Qt.binding(function() { return root.appController; });
                    item.mediaTitle = Qt.binding(function() { return playbackCoordinator.currentTitle; });
                    item.mediaSubtitle = Qt.binding(function() { return playbackCoordinator.currentSubtitle; });
                    item.osdVisible = Qt.binding(function() { return root.osdVisible; });
                    item.loadingStream = Qt.binding(function() { return playbackCoordinator.loading; });
                    item.isFullscreen = Qt.binding(function() {
                        return Boolean(rootWindow && rootWindow.visibility === Window.FullScreen);
                    });
                    item.nextEpisodeReady = Qt.binding(function() { return playbackCoordinator.nextEpisodeReady; });
                    item.nextEpisodeLabel = Qt.binding(function() { return playbackCoordinator.nextEpisodeLabel; });
                    if (item.hasOwnProperty("sidebars")) {
                        item.sidebars = Qt.binding(function() {
                            return root.pluginManager ? root.pluginManager.activeSidebars : [];
                        });
                    }
                    if (item.hasOwnProperty("activeSidebarId")) {
                        item.activeSidebarId = Qt.binding(function() { return root.activeSidebarId; });
                    }
                }

                Connections {
                    target: osdLoader.item
                    ignoreUnknownSignals: true
                    function onUserInteracted() { root.wakeOsd(); }
                    function onClosePlayerRequested() { root.exitRequested(); }
                    function onToggleFullscreenRequested() { root.toggleFullscreen(); }
                    function onTriggerNextEpisodeRequested() { playbackCoordinator.playNextEpisode(); }
                    function onToggleSidebarRequested(pluginId) { root.toggleSidebar(pluginId); }
                }
            }

            Repeater {
                id: osdOverlayRepeater
                model: root.pluginManager ? root.pluginManager.activeOsdOverlays : []
                delegate: Loader {
                    id: overlayLoader
                    required property var modelData
                    anchors.fill: parent
                    active: root.visible
                    Component.onCompleted: {
                        var props = {
                            pluginApi: root.pluginManager.bridgeForPlugin(modelData.pluginId)
                        };
                        setSource(modelData.qmlUrl, props);
                    }
                    onLoaded: {
                        if (item && item.hasOwnProperty("theme")) {
                            item.theme = Qt.binding(function() { return root.theme; });
                        }
                    }
                    Connections {
                        target: overlayLoader.item
                        ignoreUnknownSignals: true
                        function onReleaseFocusRequested() {
                            if (root.active) root.forceActiveFocus();
                        }
                    }
                }
            }
        }

        Item {
            id: sidebarContainer
            readonly property bool shown: root.activeSidebarId.length > 0
            readonly property var activeSidebarLoader: {
                if (root.activeSidebarId.length === 0) return null;
                for (var i = 0; i < sidebarRepeater.count; ++i) {
                    var ld = sidebarRepeater.itemAt(i);
                    if (ld && ld.modelData && ld.modelData.pluginId === root.activeSidebarId) {
                        return ld;
                    }
                }
                return null;
            }
            readonly property var activeSidebarItem: activeSidebarLoader ? activeSidebarLoader.item : null
            readonly property bool liveResizing: Boolean(activeSidebarItem && activeSidebarItem.resizingWidth === true)
            readonly property int maxAllowedWidth: Math.max(240, Math.min(640, Math.round(root.width * 0.55)))
            readonly property int targetWidth: {
                if (!root.pluginManager || root.activeSidebarId.length === 0) return 0;
                if (activeSidebarItem && activeSidebarItem.requestedWidth !== undefined) {
                    var rw = Number(activeSidebarItem.requestedWidth);
                    if (!isNaN(rw) && rw > 0) {
                        return Math.max(240, Math.min(maxAllowedWidth, Math.round(rw)));
                    }
                }
                var list = root.pluginManager.activeSidebars;
                for (var i = 0; i < list.length; ++i) {
                    if (list[i].pluginId === root.activeSidebarId) {
                        return Math.max(240, Math.min(maxAllowedWidth, list[i].width || 340));
                    }
                }
                return 340;
            }
            Layout.fillHeight: true
            Layout.preferredWidth: shown ? targetWidth : 0
            opacity: shown ? 1.0 : 0.0
            visible: Layout.preferredWidth > 1 || opacity > 0.01
            clip: true

            Behavior on Layout.preferredWidth {
                enabled: !sidebarContainer.liveResizing
                NumberAnimation {
                    duration: theme.animSlide
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveEnter
                }
            }
            Behavior on opacity {
                NumberAnimation {
                    duration: theme.animMedium
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveStandard
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 1
                color: theme.surfaceBorder
                z: 2
            }

            Repeater {
                id: sidebarRepeater
                model: root.pluginManager ? root.pluginManager.activeSidebars : []
                delegate: Loader {
                    required property var modelData
                    anchors.fill: parent
                    active: root.visible
                    visible: root.activeSidebarId === modelData.pluginId
                    Component.onCompleted: {
                        setSource(modelData.qmlUrl, {
                            pluginApi: root.pluginManager.bridgeForPlugin(modelData.pluginId)
                        });
                    }
                    onLoaded: {
                        if (item && item.hasOwnProperty("theme")) {
                            item.theme = Qt.binding(function() { return root.theme; });
                        }
                    }
                }
            }
        }
    }

    Keys.onPressed: function(event) {
        var focusItem = rootWindow ? rootWindow.activeFocusItem : null;
        var inTextInput = Boolean(focusItem && (focusItem.cursorPosition !== undefined || focusItem.canPaste !== undefined));
        if (inTextInput) {
            return;
        }

        var nonMods = event.modifiers & (Qt.ShiftModifier | Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier);
        if (nonMods === 0 && !event.isAutoRepeat &&
            (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
            if (root.tryOpenOverlayQuickChat()) {
                event.accepted = true;
                return;
            }
        }

        root.wakeOsd();
        if (root.pluginManager && root.pluginManager.dispatchKeyEvent(event.key, event.modifiers)) {
            event.accepted = true;
            return;
        }
        var hasExplicit = mpvController.hasExplicitInputBinding(event.key, event.modifiers, event.text);
        if (hasExplicit) {
            if (mpvController.handleKeyInput(event.key, event.modifiers, event.text)) {
                event.accepted = true;
                return;
            }
        }
        var nonShiftMods = event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier);
        if (nonShiftMods === 0) {
            if (event.key === Qt.Key_Space || event.key === Qt.Key_K) {
                mpvController.togglePause();
                event.accepted = true;
                return;
            } else if (event.key === Qt.Key_Left) {
                mpvController.seekRelative((event.modifiers & Qt.ShiftModifier) ? -30 : -5);
                event.accepted = true;
                return;
            } else if (event.key === Qt.Key_Right) {
                mpvController.seekRelative((event.modifiers & Qt.ShiftModifier) ? 30 : 5);
                event.accepted = true;
                return;
            } else if (event.key === Qt.Key_J) {
                mpvController.seekRelative(-10);
                event.accepted = true;
                return;
            } else if (event.key === Qt.Key_L) {
                mpvController.seekRelative(10);
                event.accepted = true;
                return;
            } else if (event.key === Qt.Key_Up) {
                mpvController.setVolume(mpvController.volume + 5);
                event.accepted = true;
                return;
            } else if (event.key === Qt.Key_Down) {
                mpvController.setVolume(mpvController.volume - 5);
                event.accepted = true;
                return;
            } else if (event.key === Qt.Key_M) {
                mpvController.setMuted(!mpvController.muted);
                event.accepted = true;
                return;
            } else if (event.key === Qt.Key_F) {
                root.toggleFullscreen();
                event.accepted = true;
                return;
            } else if (event.key === Qt.Key_S) {
                mpvController.setSubVisible(!mpvController.subVisible);
                event.accepted = true;
                return;
            } else if (event.key === Qt.Key_N && playbackCoordinator.nextEpisodeReady) {
                playbackCoordinator.playNextEpisode();
                event.accepted = true;
                return;
            }
        }
        if (!hasExplicit && mpvController.handleKeyInput(event.key, event.modifiers, event.text)) {
            event.accepted = true;
        }
    }

    Keys.onReleased: function(event) {
        if (event.key === Qt.Key_Escape && !event.isAutoRepeat) {
            event.accepted = true;
            if (root.tryCloseOverlayQuickChat()) {
                root.forceActiveFocus();
            } else if (osdLoader.item && osdLoader.item.activePopup && osdLoader.item.activePopup.length > 0) {
                osdLoader.item.activePopup = "";
            } else if (root.activeSidebarId.length > 0) {
                root.activeSidebarId = "";
                root.forceActiveFocus();
            } else if (rootWindow && rootWindow.visibility === Window.FullScreen) {
                rootWindow.showNormal();
            } else {
                root.exitRequested();
            }
        }
    }
}
