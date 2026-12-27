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
    property bool modalOverlayActive: false
    property bool _ignoreNextEscapeRelease: false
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
        if (root.modalOverlayActive) return;
        osdVisible = true;
        osdHideTimer.restart();
    }

    function showHud(iconName, labelText, ratioOpt) {
        if (osdLoader.item && typeof osdLoader.item.showHudFeedback === "function") {
            osdLoader.item.showHudFeedback(iconName, labelText, ratioOpt !== undefined ? ratioOpt : -1);
        }
    }

    function fallbackMatchingPlayerAction(qtKey, qtModifiers) {
        var nonShiftMods = qtModifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier);
        if (nonShiftMods !== 0) return "";
        var hasShift = (qtModifiers & Qt.ShiftModifier) !== 0;
        if (!hasShift) {
            if (qtKey === Qt.Key_Space) return "play_pause";
            if (qtKey === Qt.Key_K) return "play_pause_alt";
            if (qtKey === Qt.Key_Left) return "seek_back_short";
            if (qtKey === Qt.Key_Right) return "seek_fwd_short";
            if (qtKey === Qt.Key_J) return "seek_back_med";
            if (qtKey === Qt.Key_L) return "seek_fwd_med";
            if (qtKey === Qt.Key_Up) return "volume_up";
            if (qtKey === Qt.Key_Down) return "volume_down";
            if (qtKey === Qt.Key_M) return "mute";
            if (qtKey === Qt.Key_F) return "fullscreen";
            if (qtKey === Qt.Key_S) return "subtitles";
            if (qtKey === Qt.Key_N) return "next_episode";
        } else {
            if (qtKey === Qt.Key_Left) return "seek_back_long";
            if (qtKey === Qt.Key_Right) return "seek_fwd_long";
        }
        return "";
    }

    function executePlayerAction(actionId) {
        if (!mpvController) return false;
        if (actionId === "play_pause" || actionId === "play_pause_alt") {
            var willPause = !mpvController.paused;
            mpvController.togglePause();
            root.wakeOsd();
            root.showHud(willPause ? "pause" : "play_arrow", willPause ? "Paused" : "Playing");
            return true;
        }
        if (actionId === "seek_back_short") {
            mpvController.seekRelative(-5);
            root.wakeOsd();
            root.showHud("replay_5", "-5s");
            return true;
        }
        if (actionId === "seek_fwd_short") {
            mpvController.seekRelative(5);
            root.wakeOsd();
            root.showHud("forward_5", "+5s");
            return true;
        }
        if (actionId === "seek_back_med") {
            mpvController.seekRelative(-10);
            root.wakeOsd();
            root.showHud("replay_10", "-10s");
            return true;
        }
        if (actionId === "seek_fwd_med") {
            mpvController.seekRelative(10);
            root.wakeOsd();
            root.showHud("forward_10", "+10s");
            return true;
        }
        if (actionId === "seek_back_long") {
            mpvController.seekRelative(-30);
            root.wakeOsd();
            root.showHud("replay_30", "-30s");
            return true;
        }
        if (actionId === "seek_fwd_long") {
            mpvController.seekRelative(30);
            root.wakeOsd();
            root.showHud("forward_30", "+30s");
            return true;
        }
        if (actionId === "volume_up") {
            var nextUp = Math.min(150, mpvController.volume + 5);
            mpvController.setVolume(nextUp);
            root.wakeOsd();
            root.showHud("volume_up", "Volume " + Math.round(nextUp) + "%", nextUp / 150.0);
            return true;
        }
        if (actionId === "volume_down") {
            var nextDown = Math.max(0, mpvController.volume - 5);
            mpvController.setVolume(nextDown);
            root.wakeOsd();
            root.showHud(nextDown <= 0 ? "volume_off" : "volume_down",
                         "Volume " + Math.round(nextDown) + "%", nextDown / 150.0);
            return true;
        }
        if (actionId === "mute") {
            var nextMute = !mpvController.muted;
            mpvController.setMuted(nextMute);
            root.wakeOsd();
            root.showHud(nextMute ? "volume_off" : "volume_up",
                         nextMute ? "Muted" : ("Volume " + Math.round(mpvController.volume) + "%"),
                         nextMute ? 0.0 : (mpvController.volume / 150.0));
            return true;
        }
        if (actionId === "fullscreen") {
            root.toggleFullscreen();
            root.wakeOsd();
            return true;
        }
        if (actionId === "subtitles") {
            var nextSub = !mpvController.subVisible;
            mpvController.setSubVisible(nextSub);
            root.wakeOsd();
            root.showHud(nextSub ? "subtitles" : "subtitles_off",
                         nextSub ? "Subtitles On" : "Subtitles Off");
            return true;
        }
        if (actionId === "next_episode" && playbackCoordinator && playbackCoordinator.nextEpisodeReady) {
            playbackCoordinator.playNextEpisode();
            root.wakeOsd();
            return true;
        }
        return false;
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

    function recomputeModalOverlay() {
        var anyModal = false;
        for (var i = 0; i < osdOverlayRepeater.count; ++i) {
            var ld = osdOverlayRepeater.itemAt(i);
            if (ld && ld.item && ld.item.capturesKeys === true) {
                anyModal = true;
                break;
            }
        }
        modalOverlayActive = anyModal;
    }

    function tryCloseModalOverlay() {
        var closed = false;
        for (var i = 0; i < osdOverlayRepeater.count; ++i) {
            var ld = osdOverlayRepeater.itemAt(i);
            if (ld && ld.item && ld.item.capturesKeys === true) {
                if (typeof ld.item.closeModal === "function") {
                    ld.item.closeModal();
                } else {
                    ld.item.capturesKeys = false;
                }
                closed = true;
            }
        }
        recomputeModalOverlay();
        return closed;
    }

    onModalOverlayActiveChanged: {
        if (modalOverlayActive && osdLoader.item && osdLoader.item.hasOwnProperty("activePopup")) {
            osdLoader.item.activePopup = "";
        }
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
                if (!root.modalOverlayActive) {
                    root.osdVisible = true;
                }
                osdHideTimer.stop();
            } else {
                osdHideTimer.restart();
            }
        }
        function onVolumeChanged() {
            if (root.active && !root.modalOverlayActive) root.wakeOsd();
        }
        function onMutedChanged() {
            if (root.active && !root.modalOverlayActive) root.wakeOsd();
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
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                cursorShape: (root.osdVisible || root.modalOverlayActive)
                             ? Qt.ArrowCursor : Qt.BlankCursor
                onPositionChanged: root.wakeOsd()
                onClicked: function(mouse) {
                    if (mouse.button === Qt.RightButton) {
                        root.forceActiveFocus();
                        if (root.tryCloseModalOverlay()) {
                            return;
                        }
                        if (osdLoader.item && osdLoader.item.activePopup && osdLoader.item.activePopup.length > 0) {
                            osdLoader.item.activePopup = "";
                        }
                        return;
                    }
                    if (root.tryCloseModalOverlay()) {
                        root.forceActiveFocus();
                        return;
                    }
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
                onDoubleClicked: function(mouse) {
                    if (mouse.button !== Qt.LeftButton) return;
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
                    if (item.hasOwnProperty("modalOverlayActive")) {
                        item.modalOverlayActive = Qt.binding(function() {
                            return root.modalOverlayActive;
                        });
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
                onCountChanged: Qt.callLater(root.recomputeModalOverlay)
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
                    Component.onDestruction: Qt.callLater(root.recomputeModalOverlay)
                    onLoaded: {
                        if (item && item.hasOwnProperty("theme")) {
                            item.theme = Qt.binding(function() { return root.theme; });
                        }
                        if (item && item.hasOwnProperty("seekHover")) {
                            item.seekHover = Qt.binding(function() {
                                var o = osdLoader.item;
                                return {
                                    active: Boolean(o && o.seekHoverActive && root.osdVisible && !root.modalOverlayActive),
                                    ratio: (o && o.seekHoverRatio !== undefined) ? Number(o.seekHoverRatio) : 0.0,
                                    seconds: (o && o.seekHoverSeconds !== undefined) ? Number(o.seekHoverSeconds) : 0.0,
                                    anchorX: (o && o.seekHoverX !== undefined) ? Number(o.seekHoverX) : 0.0,
                                    anchorY: (o && o.seekHoverY !== undefined) ? Number(o.seekHoverY) : 0.0,
                                    osdWidth: root.width,
                                    osdHeight: root.height
                                };
                            });
                        }
                        root.recomputeModalOverlay();
                    }
                    Connections {
                        target: overlayLoader.item
                        ignoreUnknownSignals: true
                        function onReleaseFocusRequested() {
                            if (root.active) root.forceActiveFocus();
                        }
                        function onCapturesKeysChanged() {
                            root.recomputeModalOverlay();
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

        // 1. Active modal plugin overlay (e.g. SubDL search/picker): absorb shortcut keys unobstructed.
        if (root.modalOverlayActive) {
            if (event.key === Qt.Key_Escape && !event.isAutoRepeat) {
                if (root.tryCloseModalOverlay()) {
                    root._ignoreNextEscapeRelease = true;
                    root.forceActiveFocus();
                }
            }
            event.accepted = true;
            return;
        }

        var popupOpen = Boolean(osdLoader.item && osdLoader.item.activePopup && osdLoader.item.activePopup.length > 0);

        // 2. Enabled Relay plugin actions (Syncplay quick chat yields automatically when popup/modal owns key).
        if (!popupOpen && root.pluginManager &&
            root.pluginManager.dispatchPlayerKeyEvent(event.key, event.modifiers, event.text, event.isAutoRepeat)) {
            event.accepted = true;
            return;
        }

        // 3. Rebindable Relay player shortcuts.
        var actionId = root.pluginManager
            ? root.pluginManager.matchingPlayerAction(event.key, event.modifiers, event.text)
            : root.fallbackMatchingPlayerAction(event.key, event.modifiers);
        if (actionId.length > 0 && root.executePlayerAction(actionId)) {
            event.accepted = true;
            return;
        }
    }

    Keys.onReleased: function(event) {
        if (event.key === Qt.Key_Escape && !event.isAutoRepeat) {
            event.accepted = true;
            if (root._ignoreNextEscapeRelease) {
                root._ignoreNextEscapeRelease = false;
                return;
            }
            if (root.tryCloseModalOverlay()) {
                root.forceActiveFocus();
            } else if (root.tryCloseOverlayQuickChat()) {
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
