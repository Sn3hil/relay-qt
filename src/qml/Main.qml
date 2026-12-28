import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Window
import "theme"
import "components"
import "views"
import "player"

ApplicationWindow {
    id: rootWindow
    width: 1280
    height: 832
    minimumWidth: 480
    minimumHeight: 420
    visible: true
    title: "Relay"
    flags: Qt.platform.os === "osx"
           ? (Qt.Window | Qt.ExpandedClientAreaHint | Qt.NoTitleBarBackgroundHint)
           : Qt.Window
    color: Qt.platform.os === "osx" ? "transparent" : theme.bgCanvas
    topPadding: 0
    leftPadding: 0
    rightPadding: 0
    bottomPadding: 0

    property string activeTab: "movies"
    property string subPage: ""
    property string selectedMovieKey: ""
    property bool keyringWarningDismissed: false
    property bool uiScaleHudReady: false
    readonly property bool macTitlebarOverlay: Qt.platform.os === "osx" &&
                                               rootWindow.visibility !== Window.FullScreen

    ThemeTokens {
        id: theme
        themeManager: ctxThemeManager
        appConfig: ctxConfig
        appController: ctxApp
        onUiScaleChanged: {
            if (!rootWindow.uiScaleHudReady) {
                rootWindow.uiScaleHudReady = true;
                return;
            }
            scaleHudTimer.restart();
        }
    }

    readonly property string effectiveHeroColorUrl:
        (ctxAuth.authenticated && !playerView.active &&
         rootWindow.subPage === "" && rootWindow.activeTab !== "settings")
        ? browseView.activeHeroImageUrl
        : ""

    onEffectiveHeroColorUrlChanged: ctxApp.updateHeroBannerAccentUrl(effectiveHeroColorUrl)

    Component.onCompleted: {
        uiScaleHudReady = true;
        ctxApp.updateHeroBannerAccentUrl(effectiveHeroColorUrl);
    }

    Rectangle {
        anchors.fill: parent
        color: theme.bgCanvas
    }

    function switchTab(tabId) {
        if (!ctxAuth.authenticated || playerView.active) return;
        activeTab = tabId;
        subPage = "";
        if (tabId === "settings") {
            settingsView.focusPrimary();
        } else {
            browseView.focusPrimary(false);
        }
    }

    function openMovieByKey(groupKey) {
        if (!groupKey || groupKey.length === 0) return;
        selectedMovieKey = groupKey;
        subPage = "movieDetails";
        movieDetailsView.focusPrimary();
    }

    function openShowByTitle(showTitle, startYear) {
        ctxApp.openShowDetails(showTitle, startYear);
        subPage = "showDetails";
        showDetailsView.focusPrimary();
    }

    function isEditableItem(item) {
        if (!item) return false;
        return item.cursorPosition !== undefined || item.canPaste !== undefined ||
               item.isKeyRecorder === true;
    }

    function isRecordingShortcut() {
        return Boolean(rootWindow.activeFocusItem && rootWindow.activeFocusItem.isKeyRecorder === true);
    }

    Timer {
        id: scaleHudTimer
        interval: 950
        repeat: false
    }

    Item {
        id: globalKeyScope
        anchors.fill: parent

        Shortcut {
            sequences: ["Alt+1"]
            enabled: ctxAuth.authenticated && !playerView.active && !rootWindow.isRecordingShortcut()
            onActivated: rootWindow.switchTab("home")
        }
        Shortcut {
            sequences: ["Alt+2"]
            enabled: ctxAuth.authenticated && !playerView.active && !rootWindow.isRecordingShortcut()
            onActivated: rootWindow.switchTab("movies")
        }
        Shortcut {
            sequences: ["Alt+3"]
            enabled: ctxAuth.authenticated && !playerView.active && !rootWindow.isRecordingShortcut()
            onActivated: rootWindow.switchTab("shows")
        }
        Shortcut {
            sequences: ["Alt+4"]
            enabled: ctxAuth.authenticated && !playerView.active && !rootWindow.isRecordingShortcut()
            onActivated: rootWindow.switchTab("settings")
        }
        Shortcut {
            sequences: ["Ctrl+F", "/"]
            enabled: ctxAuth.authenticated && !playerView.active && rootWindow.subPage === "" &&
                     !rootWindow.isEditableItem(rootWindow.activeFocusItem)
            onActivated: {
                if (rootWindow.activeTab === "settings") rootWindow.switchTab("movies");
                topNav.focusSearch();
            }
        }
        Shortcut {
            sequences: ["Alt+Left", "Back"]
            enabled: ctxAuth.authenticated && !playerView.active && !rootWindow.isRecordingShortcut()
            onActivated: {
                if (versionDialog.open) {
                    versionDialog.closed();
                } else if (rootWindow.subPage === "movieDetails") {
                    rootWindow.subPage = "";
                    browseView.focusPrimary(true);
                } else if (rootWindow.subPage === "showDetails") {
                    if (showDetailsView.seasonMenuOpen) showDetailsView.seasonMenuOpen = false;
                    else if (showDetailsView.selectedEpisodeIndex >= 0) showDetailsView.selectedEpisodeIndex = -1;
                    else {
                        rootWindow.subPage = "";
                        browseView.focusPrimary(true);
                    }
                }
            }
        }
    }

    Repeater {
        model: ctxPluginManager ? ctxPluginManager.activeEntryPlugins : []
        delegate: Loader {
            required property var modelData
            Component.onCompleted: {
                setSource(modelData.qmlUrl, {
                    pluginApi: ctxPluginManager.bridgeForPlugin(modelData.pluginId)
                });
            }
        }
    }

    Item {
        id: mainWorkspace
        anchors.fill: parent
        opacity: (ctxAuth.authenticated && !ctxAuth.initializing && !playerView.active) ? 1.0 : 0.0
        visible: opacity > 0.01

        onVisibleChanged: {
            if (visible && !playerView.active && rootWindow.subPage === "") {
                if (rootWindow.activeTab === "settings") settingsView.focusPrimary();
                else browseView.focusPrimary(false);
            }
        }

        Keys.onPressed: function(event) {
            if (playerView.active || versionDialog.open || !ctxAuth.authenticated) return;

            if (event.key === Qt.Key_Escape) {
                if (rootWindow.subPage === "showDetails") {
                    if (showDetailsView.seasonMenuOpen) {
                        showDetailsView.seasonMenuOpen = false;
                        event.accepted = true;
                    } else {
                        rootWindow.subPage = "";
                        browseView.focusPrimary(true);
                        event.accepted = true;
                    }
                    return;
                }
                if (rootWindow.subPage === "movieDetails") {
                    rootWindow.subPage = "";
                    browseView.focusPrimary(true);
                    event.accepted = true;
                    return;
                }
                if (topNav.searchExpanded || topNav.searchText.length > 0) {
                    topNav.clearAndCloseSearch();
                    browseView.focusPrimary(true);
                    event.accepted = true;
                    return;
                }
            }

            if (rootWindow.subPage === "" &&
                (rootWindow.activeTab === "movies" || rootWindow.activeTab === "shows") &&
                !rootWindow.isEditableItem(rootWindow.activeFocusItem)) {
                var cleanMods = event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier);
                var activeQueryLen = rootWindow.activeTab === "shows"
                                     ? ctxApp.tvShowsModel.searchQuery.length
                                     : ctxApp.moviesModel.searchQuery.length;
                if (event.key === Qt.Key_Backspace && cleanMods === 0 && activeQueryLen > 0) {
                    event.accepted = true;
                    topNav.focusSearch();
                    return;
                }
                if (cleanMods === 0 && event.text && event.text.length === 1) {
                    var ch = event.text;
                    if (ch >= "!" && ch <= "~" && ch !== "/") {
                        event.accepted = true;
                        topNav.appendSearchAndFocus(ch);
                        return;
                    }
                }
            }
        }

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animMedium
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }

        BrowseView {
            id: browseView
            readonly property bool shown: rootWindow.subPage === "" && rootWindow.activeTab !== "settings"
            anchors.fill: parent
            opacity: shown ? 1.0 : 0.0
            visible: opacity > 0.01
            theme: theme
            appController: ctxApp
            macTitlebarOverlay: rootWindow.macTitlebarOverlay
            mode: rootWindow.activeTab
            onOpenMovie: function(groupKey) {
                rootWindow.openMovieByKey(groupKey);
            }
            onOpenShow: function(showTitle, startYear) {
                rootWindow.openShowByTitle(showTitle, startYear);
            }
            onMoveFocusToTopNav: topNav.focusActiveTabButton()

            Behavior on opacity {
                NumberAnimation {
                    duration: theme.animMedium
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveStandard
                }
            }
        }

        MovieDetailsView {
            id: movieDetailsView
            readonly property bool shown: rootWindow.subPage === "movieDetails"
            anchors.fill: parent
            opacity: shown ? 1.0 : 0.0
            visible: opacity > 0.01
            theme: theme
            appController: ctxApp
            macTitlebarOverlay: rootWindow.macTitlebarOverlay
            movieGroupKey: rootWindow.selectedMovieKey
            onBackRequested: {
                rootWindow.subPage = "";
                browseView.focusPrimary(true);
            }
            onOpenMovie: function(groupKey) {
                rootWindow.selectedMovieKey = groupKey;
                movieDetailsView.focusPrimary();
            }
            onSelectVersionRequested: function(title, year, versions) {
                versionDialog.pendingEpisode = null;
                versionDialog.movieTitle = title;
                versionDialog.movieYear = year;
                versionDialog.versions = versions;
                versionDialog.open = true;
            }

            transform: Translate {
                x: movieDetailsView.shown ? 0 : 28
                Behavior on x {
                    NumberAnimation {
                        duration: theme.animSlide
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: theme.curveEnter
                    }
                }
            }
            Behavior on opacity {
                NumberAnimation {
                    duration: theme.animMedium
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveEnter
                }
            }
        }

        ShowDetailsView {
            id: showDetailsView
            readonly property bool shown: rootWindow.subPage === "showDetails"
            anchors.fill: parent
            opacity: shown ? 1.0 : 0.0
            visible: opacity > 0.01
            theme: theme
            appController: ctxApp
            macTitlebarOverlay: rootWindow.macTitlebarOverlay
            onBackRequested: {
                rootWindow.subPage = "";
                browseView.focusPrimary(true);
            }
            onSelectVersionRequested: function(title, versions, episodeMeta) {
                versionDialog.pendingEpisode = episodeMeta;
                versionDialog.movieTitle = title;
                versionDialog.movieYear = "";
                versionDialog.versions = versions;
                versionDialog.open = true;
            }

            transform: Translate {
                x: showDetailsView.shown ? 0 : 28
                Behavior on x {
                    NumberAnimation {
                        duration: theme.animSlide
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: theme.curveEnter
                    }
                }
            }
            Behavior on opacity {
                NumberAnimation {
                    duration: theme.animMedium
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveEnter
                }
            }
        }

        SettingsView {
            id: settingsView
            readonly property bool shown: rootWindow.subPage === "" && rootWindow.activeTab === "settings"
            anchors.fill: parent
            opacity: shown ? 1.0 : 0.0
            visible: opacity > 0.01
            theme: theme
            config: ctxConfig
            authManager: ctxAuth
            appController: ctxApp
            mpvController: ctxMpv
            themeManager: ctxThemeManager
            pluginManager: ctxPluginManager
            macTitlebarOverlay: rootWindow.macTitlebarOverlay
            onMoveFocusToTopNav: topNav.focusActiveTabButton()

            transform: Translate {
                y: settingsView.shown ? 0 : 14
                Behavior on y {
                    NumberAnimation {
                        duration: theme.animMedium
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: theme.curveEnter
                    }
                }
            }
            Behavior on opacity {
                NumberAnimation {
                    duration: theme.animMedium
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveStandard
                }
            }
        }

        Rectangle {
            objectName: "topNavScrim"
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: topNav.anchors.topMargin + topNav.height + (topNav.splitMode ? 20 : 32)
            opacity: topNav.shown ? 1.0 : 0.0
            visible: opacity > 0.01
            z: 40
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#B3000000" }
                GradientStop { position: 0.45; color: "#73000000" }
                GradientStop { position: 0.78; color: "#26000000" }
                GradientStop { position: 1.0; color: "transparent" }
            }

            Rectangle {
                anchors.fill: parent
                opacity: topNav.splitMode ? 0.0 : 1.0
                visible: opacity > 0.01
                gradient: Gradient {
                    GradientStop { position: 0.0; color: "#D9000000" }
                    GradientStop { position: 0.52; color: "#B3000000" }
                    GradientStop { position: 0.80; color: "#59000000" }
                    GradientStop { position: 1.0; color: "transparent" }
                }

                Behavior on opacity {
                    NumberAnimation {
                        duration: 280
                        easing.type: Easing.OutCubic
                    }
                }
            }

            Behavior on height {
                NumberAnimation {
                    duration: 280
                    easing.type: Easing.OutCubic
                }
            }

            Behavior on opacity {
                NumberAnimation {
                    duration: theme.animFast
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveStandard
                }
            }
        }

        Item {
            visible: rootWindow.macTitlebarOverlay
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 36
            z: 45

            DragHandler {
                target: null
                onActiveChanged: if (active) rootWindow.startSystemMove()
            }
        }

        TopNavPill {
            id: topNav
            readonly property bool shown: rootWindow.subPage === ""
            opacity: shown ? 1.0 : 0.0
            visible: opacity > 0.01
            anchors.top: parent.top
            anchors.topMargin: rootWindow.macTitlebarOverlay ? 38 : (topNav.compactHeight ? 8 : 12)
            anchors.horizontalCenter: parent.horizontalCenter
            z: 50
            theme: theme
            activeTab: rootWindow.activeTab
            splitEligible: rootWindow.subPage === "" && rootWindow.activeTab !== "settings" && browseView.showingHero
            scrolled: rootWindow.activeTab === "settings" || browseView.navScrolled
            refreshing: ctxApp.loadingLibrary

            Behavior on anchors.topMargin {
                SpringAnimation {
                    spring: 3.8
                    damping: 0.34
                    epsilon: 0.25
                }
            }
            onTabSelected: function(tabId) {
                rootWindow.switchTab(tabId);
            }
            onSearchTextEdited: function(text) {
                ctxApp.moviesModel.searchQuery = text;
                ctxApp.tvShowsModel.searchQuery = text;
            }
            onRefreshRequested: ctxApp.refreshLibrary(true)
            onMoveFocusDownRequested: {
                if (rootWindow.activeTab === "settings") settingsView.focusPrimary();
                else browseView.focusPrimary(false);
            }

            transform: Translate {
                y: topNav.shown ? 0 : -16
                Behavior on y {
                    NumberAnimation {
                        duration: theme.animMedium
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: theme.curveEnter
                    }
                }
            }
            Behavior on opacity {
                NumberAnimation {
                    duration: theme.animFast
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveStandard
                }
            }
        }
    }

    // Sign-In screen (never flashes while startup session check is running)
    AuthView {
        id: authView
        anchors.fill: parent
        opacity: (!ctxAuth.authenticated && !ctxAuth.initializing) ? 1.0 : 0.0
        visible: opacity > 0.01
        theme: theme
        authManager: ctxAuth
        config: ctxConfig
        onVisibleChanged: if (visible) focusPrimary()
        Behavior on opacity {
            NumberAnimation {
                duration: theme.animMedium
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }
    }

    SplashView {
        id: splashView
        active: ctxAuth.initializing
        z: 95
        theme: theme
    }

    PlayerView {
        id: playerView
        readonly property bool active: ctxPlayback.active
        anchors.fill: parent
        opacity: active ? 1.0 : 0.0
        visible: opacity > 0.01
        scale: active ? 1.0 : 0.985
        z: 80
        theme: theme
        mpvController: ctxMpv
        playbackCoordinator: ctxPlayback
        appController: ctxApp
        themeManager: ctxThemeManager
        pluginManager: ctxPluginManager
        rootWindow: rootWindow
        onExitRequested: {
            if (rootWindow.visibility === Window.FullScreen) {
                rootWindow.showNormal();
            }
            ctxPlayback.stopPlayback();
            if (rootWindow.subPage === "movieDetails") movieDetailsView.focusPrimary();
            else if (rootWindow.subPage === "showDetails") showDetailsView.focusPrimary();
            else if (rootWindow.activeTab === "settings") settingsView.focusPrimary();
            else browseView.focusPrimary(true);
        }

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animMedium
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveEnter
            }
        }
        Behavior on scale {
            NumberAnimation {
                duration: theme.animSlide
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveEnter
            }
        }
    }

    SelectVersionDialog {
        id: versionDialog
        property var pendingEpisode: null
        theme: theme
        onClosed: {
            open = false;
            pendingEpisode = null;
            if (rootWindow.subPage === "movieDetails") movieDetailsView.focusPrimary();
            else if (rootWindow.subPage === "showDetails") showDetailsView.focusPrimary();
        }
        onVersionChosen: function(v) {
            var ep = pendingEpisode;
            open = false;
            pendingEpisode = null;
            if (ep) {
                ctxApp.playEpisode(
                    v.accountId, v.torrentId, v.fileId,
                    ep.showTitle, ep.seasonNumber, ep.episodeNumber, ep.episodeTitle);
            } else {
                ctxApp.playMovieVersion(
                    v.accountId, v.torrentId, v.fileId, movieTitle, movieYear);
            }
        }
    }

    Rectangle {
        opacity: scaleHudTimer.running ? 1.0 : 0.0
        visible: opacity > 0.01
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 28
        implicitWidth: hudRow.implicitWidth + 24
        implicitHeight: 34
        radius: 17
        color: "#E0141416"
        border.color: theme.surfaceDialogBorder
        border.width: 1
        z: 190

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animFast
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }

        RowLayout {
            id: hudRow
            anchors.centerIn: parent
            spacing: 8
            MaterialIcon {
                icon: "display_settings"
                size: 16
                color: theme.accent
            }
            Text {
                text: "Interface Size: " + Math.round(theme.uiScale * 100) + "%"
                textFormat: Text.PlainText
                color: theme.textPrimary
                font.family: theme.fontFamilyBody
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }
        }
    }

    ToastBanner {
        anchors.top: parent.top
        anchors.topMargin: topNav.shown
                           ? (topNav.y + topNav.height + 10)
                           : (rootWindow.macTitlebarOverlay ? 44 : 16)
        anchors.left: parent.left
        anchors.right: parent.right
        z: 200
        theme: theme
        keyringWarningVisible: ctxAuth.ephemeralSessionWarning && !rootWindow.keyringWarningDismissed
        keyringWarningText: ctxAuth.keyringWarningMessage
        transientVisible: ctxApp.toastVisible
        transientText: ctxApp.toastMessage
        transientLevel: ctxApp.toastLevel
        onDismissKeyringWarning: rootWindow.keyringWarningDismissed = true
        onDismissTransient: ctxApp.dismissToast()
    }
}
