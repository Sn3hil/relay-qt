import QtQuick
import QtQuick.Effects
import QtQuick.Layouts
import "../components"

Item {
    id: root
    required property var theme
    required property var appController
    property string mode: "movies"
    property int heroIndex: 0
    property bool navScrolled: false

    property var homeHeroItem: null
    property var moviesHeroItem: null
    property var showsHeroItem: null

    readonly property int hPad: root.width < 680 ? 20 : theme.sp(39)
    readonly property int colGap: root.width < 680 ? 14 : theme.sp(22)
    readonly property real heroHeight: Math.max(
        440, Math.min(Math.round(root.width * 9 / 16), Math.max(root.height * 0.68, 540), 640))
    readonly property real rowCardW: Math.round(178 * theme.uiScale)
    readonly property real rowCardH: Math.round(267 * theme.uiScale)
    readonly property int rowCardHoverPad: Math.max(8, Math.ceil(rowCardH * 0.025))

    readonly property bool moviesFiltered: appController.moviesModel.searchQuery.length > 0
    readonly property bool showsFiltered: appController.tvShowsModel.searchQuery.length > 0
    readonly property bool showingHero: root.featuredSlides.length > 0 &&
        ((root.mode === "home") ||
         (root.mode === "movies" && !root.moviesFiltered) ||
         (root.mode === "shows" && !root.showsFiltered))
    readonly property real navThreshold: Math.max(80, (root.heroHeight - 80) * 0.5)

    signal openMovie(string groupKey)
    signal openShow(string showTitle, string startYear)
    signal moveFocusToTopNav()

    clip: true

    readonly property var featuredSlides: {
        if (root.mode === "shows") return appController.heroShows || [];
        if (root.mode === "movies") return appController.heroMovies || [];
        return appController.heroHome || [];
    }

    readonly property string activeHeroImageUrl: {
        if (!root.showingHero || root.featuredSlides.length === 0) return "";
        var idx = Math.min(root.heroIndex, root.featuredSlides.length - 1);
        var s = root.featuredSlides[idx];
        return s ? (s.backdropUrl || s.posterUrl || "") : "";
    }

    function preloadNextHeroColor() {
        if (!root.showingHero || root.featuredSlides.length <= 1) return;
        var nextIdx = (root.heroIndex + 1) % root.featuredSlides.length;
        var nextSlide = root.featuredSlides[nextIdx];
        if (nextSlide) {
            var url = nextSlide.backdropUrl || nextSlide.posterUrl || "";
            if (url.length > 0) appController.preloadHeroBannerAccentUrl(url);
        }
    }

    onHeroIndexChanged: preloadNextHeroColor()

    function currentScrollOffset() {
        if (root.mode === "home") return Math.max(0, homeScrollView.contentY);
        if (root.mode === "movies") return Math.max(0, moviesGrid.contentY - moviesGrid.originY);
        if (root.mode === "shows") return Math.max(0, showsGrid.contentY - showsGrid.originY);
        return 0;
    }

    function syncNavScrolled(force) {
        if (!root.showingHero) {
            if (!root.navScrolled) root.navScrolled = true;
            return;
        }
        var top = currentScrollOffset();
        var threshold = root.navThreshold;
        if (force) {
            root.navScrolled = (top >= threshold);
            return;
        }
        if (!root.navScrolled && top >= threshold) {
            root.navScrolled = true;
        } else if (root.navScrolled && top < Math.max(0, threshold - 24)) {
            root.navScrolled = false;
        }
    }

    function resetScrollToTop() {
        homeScrollView.stayAtTop = true;
        moviesGrid.stayAtTop = true;
        showsGrid.stayAtTop = true;
        syncNavScrolled(true);
        Qt.callLater(function() {
            homeScrollView.snapHomeToTop();
            moviesGrid.snapToTopIfPinned();
            showsGrid.snapToTopIfPinned();
            syncNavScrolled(true);
        });
    }

    onModeChanged: {
        heroIndex = 0;
        resetScrollToTop();
    }
    onShowingHeroChanged: Qt.callLater(function() { syncNavScrolled(true); })
    onFeaturedSlidesChanged: {
        if (heroIndex >= featuredSlides.length) heroIndex = 0;
        Qt.callLater(function() {
            homeScrollView.snapHomeToTop();
            moviesGrid.snapToTopIfPinned();
            showsGrid.snapToTopIfPinned();
            syncNavScrolled(true);
        });
    }

    function ensureVisibleInHome(item) {
        if (!item) return;
        var pos = item.mapToItem(homeCol, 0, 0);
        var topY = Math.max(0, pos.y - 76);
        var bottomY = pos.y + item.height + 24;
        if (topY < homeScrollView.contentY) {
            homeScrollView.contentY = topY;
        } else if (bottomY > homeScrollView.contentY + homeScrollView.height) {
            var maxScroll = Math.max(0, homeScrollView.contentHeight - homeScrollView.height);
            homeScrollView.contentY = Math.min(maxScroll, bottomY - homeScrollView.height);
        }
    }

    function focusHomeRows() {
        if (appController.continueWatchingModel.count > 0) {
            return focusHorizontalList(cwList);
        }
        if ((appController.homeMovies || []).length > 0) {
            return focusHorizontalList(homeMoviesList);
        }
        if ((appController.homeShows || []).length > 0) {
            return focusHorizontalList(homeShowsList);
        }
        return false;
    }

    function focusGridCards(grid, resetIndex) {
        if (!grid || grid.count <= 0) return false;
        if (resetIndex || grid.currentIndex < 0 || grid.currentIndex >= grid.count) {
            grid.currentIndex = 0;
        }
        grid.positionViewAtIndex(grid.currentIndex, GridView.Contain);
        if (grid.currentItem) {
            grid.currentItem.forceActiveFocus();
        } else {
            grid.forceActiveFocus();
        }
        return true;
    }

    function focusContentBelowHero() {
        if (root.mode === "home") {
            return focusHomeRows();
        }
        if (root.mode === "movies") {
            return focusGridCards(moviesGrid, true);
        }
        if (root.mode === "shows") {
            return focusGridCards(showsGrid, true);
        }
        return false;
    }

    function handleGridKeyPress(grid, filtered, heroItem, event, activateFn) {
        if (!grid || grid.count <= 0) return;
        if (heroItem && heroItem.ctaActiveFocus) return;
        if (grid.currentIndex < 0) grid.currentIndex = 0;
        if (event.key === Qt.Key_Left) {
            event.accepted = true;
            if (grid.currentIndex > 0) grid.currentIndex -= 1;
            grid.positionViewAtIndex(grid.currentIndex, GridView.Contain);
        } else if (event.key === Qt.Key_Right) {
            event.accepted = true;
            if (grid.currentIndex + 1 < grid.count) grid.currentIndex += 1;
            grid.positionViewAtIndex(grid.currentIndex, GridView.Contain);
        } else if (event.key === Qt.Key_Down) {
            event.accepted = true;
            if (grid.currentIndex + grid.cols < grid.count) grid.currentIndex += grid.cols;
            else grid.currentIndex = grid.count - 1;
            grid.positionViewAtIndex(grid.currentIndex, GridView.Contain);
        } else if (event.key === Qt.Key_Up) {
            event.accepted = true;
            if (grid.currentIndex - grid.cols >= 0) {
                grid.currentIndex -= grid.cols;
                grid.positionViewAtIndex(grid.currentIndex, GridView.Contain);
            } else if (!filtered && heroItem && root.featuredSlides.length > 0) {
                grid.positionViewAtBeginning();
                heroItem.focusCta();
            } else {
                root.moveFocusToTopNav();
            }
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            event.accepted = true;
            activateFn(grid.currentIndex);
        }
    }

    function focusPrimary(preferGrid) {
        if (!preferGrid) {
            resetScrollToTop();
        }
        if (root.mode === "home") {
            if (!preferGrid && homeHeroItem && root.featuredSlides.length > 0) {
                homeHeroItem.focusCta();
            } else if (preferGrid || (!appController.loadingLibrary && root.featuredSlides.length === 0)) {
                if (!focusHomeRows()) root.moveFocusToTopNav();
            } else {
                root.moveFocusToTopNav();
            }
        } else if (root.mode === "movies") {
            if (!preferGrid && !root.moviesFiltered) {
                if (moviesGrid.count > 0) moviesGrid.currentIndex = 0;
                if (moviesHeroItem && root.featuredSlides.length > 0) {
                    moviesHeroItem.focusCta();
                } else if (!appController.loadingLibrary && root.featuredSlides.length === 0) {
                    if (!focusGridCards(moviesGrid, false)) root.moveFocusToTopNav();
                } else {
                    root.moveFocusToTopNav();
                }
            } else if (!focusGridCards(moviesGrid, false)) {
                root.moveFocusToTopNav();
            }
        } else if (root.mode === "shows") {
            if (!preferGrid && !root.showsFiltered) {
                if (showsGrid.count > 0) showsGrid.currentIndex = 0;
                if (showsHeroItem && root.featuredSlides.length > 0) {
                    showsHeroItem.focusCta();
                } else if (!appController.loadingLibrary && root.featuredSlides.length === 0) {
                    if (!focusGridCards(showsGrid, false)) root.moveFocusToTopNav();
                } else {
                    root.moveFocusToTopNav();
                }
            } else if (!focusGridCards(showsGrid, false)) {
                root.moveFocusToTopNav();
            }
        }
    }

    function focusHorizontalList(listView) {
        if (!listView || listView.count <= 0) return false;
        if (listView.currentIndex < 0 || listView.currentIndex >= listView.count) {
            listView.currentIndex = 0;
        }
        listView.forceActiveFocus();
        ensureVisibleInHome(listView);
        return true;
    }

    Timer {
        interval: 7500
        repeat: true
        running: root.visible && root.featuredSlides.length > 1
        onTriggered: root.heroIndex = (root.heroIndex + 1) % root.featuredSlides.length
    }

    Component {
        id: heroSlideComponent

        Item {
            id: heroContainer
            readonly property var activeSlide: root.featuredSlides.length > 0
                ? root.featuredSlides[Math.min(root.heroIndex, root.featuredSlides.length - 1)]
                : null
            readonly property bool ctaActiveFocus: heroPlayBtn.activeFocus

            function focusCta() {
                heroPlayBtn.forceActiveFocus();
            }

            property real textOpacity: 1.0
            property real textOffsetY: 0.0
            onActiveSlideChanged: slideAnim.restart()

            ParallelAnimation {
                id: slideAnim
                NumberAnimation {
                    target: heroContainer
                    property: "textOpacity"
                    from: 0.0
                    to: 1.0
                    duration: theme.animSlide
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveEnter
                }
                NumberAnimation {
                    target: heroContainer
                    property: "textOffsetY"
                    from: 10
                    to: 0
                    duration: theme.animSlide
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveEnter
                }
            }

            Rectangle {
                anchors.fill: parent
                color: theme.bgCanvas
            }

            readonly property bool hasBackdrop: Boolean(heroContainer.activeSlide && heroContainer.activeSlide.backdropUrl)

            Image {
                id: heroBackdrop
                anchors.fill: parent
                source: heroContainer.activeSlide
                        ? appController.thumbnailSource(heroContainer.activeSlide.backdropUrl || heroContainer.activeSlide.posterUrl || "")
                        : ""
                fillMode: Image.PreserveAspectCrop
                verticalAlignment: Image.AlignTop
                asynchronous: true
                cache: true
                sourceSize: Qt.size(1920, 1080)
                visible: heroContainer.hasBackdrop
                opacity: status === Image.Ready ? 1.0 : 0.0
                Behavior on opacity {
                    NumberAnimation {
                        duration: 300
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: theme.curveStandard
                    }
                }
            }

            MultiEffect {
                anchors.fill: heroBackdrop
                source: heroBackdrop
                blurEnabled: true
                blurMax: 32
                blur: 0.45
                autoPaddingEnabled: false
                visible: !heroContainer.hasBackdrop && heroBackdrop.status === Image.Ready
                opacity: 0.65
            }

            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    GradientStop { position: 0.0; color: "#66000000" }
                    GradientStop { position: 0.22; color: "#1F000000" }
                    GradientStop { position: 0.58; color: "#5C000000" }
                    GradientStop { position: 1.0; color: theme.bgCanvas }
                }
            }

            ColumnLayout {
                anchors.left: parent.left
                anchors.leftMargin: root.width < 680 ? 24 : 56
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 64
                width: Math.min(parent.width - (root.width < 680 ? 48 : 112), theme.sp(640))
                spacing: 12
                opacity: heroContainer.textOpacity
                transform: Translate { y: heroContainer.textOffsetY }

                Text {
                    Layout.fillWidth: true
                    text: heroContainer.activeSlide ? heroContainer.activeSlide.title : ""
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyHeading
                    font.pixelSize: root.width < 680 ? theme.sp(28) : theme.sp(44)
                    font.bold: true
                    elide: Text.ElideRight
                    maximumLineCount: 2
                    wrapMode: Text.WordWrap
                }

                Text {
                    visible: text.length > 0
                    text: heroContainer.activeSlide ? heroContainer.activeSlide.subtitle : ""
                    textFormat: Text.PlainText
                    color: theme.textSecondary
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(16)
                }

                Text {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: heroContainer.activeSlide ? heroContainer.activeSlide.overview : ""
                    textFormat: Text.PlainText
                    color: theme.textSecondary
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(14)
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    wrapMode: Text.WordWrap
                }

                RowLayout {
                    spacing: 12
                    Layout.topMargin: 4

                    Rectangle {
                        id: heroPlayBtn
                        implicitWidth: playHeroRow.implicitWidth + 30
                        implicitHeight: Math.max(38, theme.sp(42))
                        radius: implicitHeight / 2
                        color: playHeroHover.containsMouse ? "#E8E8EE" : theme.primaryCtaBg
                        border.color: heroPlayBtn.activeFocus ? theme.selectionRing : "transparent"
                        border.width: heroPlayBtn.activeFocus ? 2 : 0
                        scale: playHeroHover.pressed ? 0.96 : (heroPlayBtn.activeFocus ? 1.03 : 1.0)
                        activeFocusOnTab: true

                        Rectangle {
                            visible: heroPlayBtn.activeFocus
                            anchors.fill: parent
                            anchors.margins: -3
                            radius: parent.radius + 3
                            color: "transparent"
                            border.color: theme.selectionRing
                            border.width: 2
                        }

                        function triggerCta() {
                            var s = heroContainer.activeSlide;
                            if (!s) return;
                            if (s.kind === "show") {
                                root.openShow(s.title, s.subtitle);
                            } else {
                                root.openMovie(s.groupKey);
                            }
                        }

                        Keys.onLeftPressed: {
                            if (root.featuredSlides.length > 1) {
                                root.heroIndex = (root.heroIndex - 1 + root.featuredSlides.length) % root.featuredSlides.length;
                            }
                        }
                        Keys.onRightPressed: {
                            if (root.featuredSlides.length > 1) {
                                root.heroIndex = (root.heroIndex + 1) % root.featuredSlides.length;
                            }
                        }
                        Keys.onUpPressed: root.moveFocusToTopNav()
                        Keys.onDownPressed: root.focusContentBelowHero()
                        Keys.onTabPressed: function(event) {
                            event.accepted = root.focusContentBelowHero();
                        }
                        Keys.onReturnPressed: triggerCta()
                        Keys.onEnterPressed: triggerCta()
                        Keys.onSpacePressed: triggerCta()

                        Behavior on color { ColorAnimation { duration: theme.animFast } }
                        Behavior on scale {
                            NumberAnimation {
                                duration: theme.animFast
                                easing.type: Easing.BezierSpline
                                easing.bezierCurve: theme.curveMicro
                            }
                        }

                        RowLayout {
                            id: playHeroRow
                            anchors.centerIn: parent
                            spacing: 6
                            MaterialIcon {
                                icon: "play_arrow"
                                size: 20
                                scaleFactor: theme.uiScale
                                color: theme.primaryCtaFg
                            }
                            Text {
                                text: heroContainer.activeSlide &&
                                      heroContainer.activeSlide.kind === "show"
                                      ? "View Series" : "Open Movie"
                                textFormat: Text.PlainText
                                color: theme.primaryCtaFg
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(15)
                                font.bold: true
                            }
                        }

                        MouseArea {
                            id: playHeroHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: heroPlayBtn.triggerCta()
                        }
                    }
                }
            }

            Row {
                visible: root.featuredSlides.length > 1
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 20
                spacing: 12

                Repeater {
                    model: root.featuredSlides.length
                    delegate: Rectangle {
                        required property int index
                        width: index === root.heroIndex ? 12 : 9
                        height: 9
                        radius: 4.5
                        color: index === root.heroIndex ? theme.selectionRing : "#FFFFFF"
                        opacity: index === root.heroIndex ? 1.0 : 0.35

                        Behavior on width {
                            NumberAnimation {
                                duration: theme.animMedium
                                easing.type: Easing.BezierSpline
                                easing.bezierCurve: theme.curveMicro
                            }
                        }
                        Behavior on opacity { NumberAnimation { duration: theme.animFast } }

                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -4
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.heroIndex = index
                        }
                    }
                }
            }
        }
    }

    Flickable {
        id: homeScrollView
        readonly property bool shown: root.mode === "home"
        property bool stayAtTop: true
        property bool _snappingToTop: false
        anchors.fill: parent
        opacity: shown ? 1.0 : 0.0
        visible: opacity > 0.01
        contentWidth: width
        contentHeight: homeCol.implicitHeight + 60
        boundsBehavior: Flickable.StopAtBounds

        function snapHomeToTop() {
            if (stayAtTop && !dragging && !moving) {
                _snappingToTop = true;
                contentY = 0;
                _snappingToTop = false;
            }
        }

        Component.onCompleted: Qt.callLater(snapHomeToTop)
        onHeightChanged: Qt.callLater(snapHomeToTop)
        onContentHeightChanged: Qt.callLater(snapHomeToTop)
        onContentYChanged: {
            if (!_snappingToTop && (dragging || moving)) {
                stayAtTop = (contentY <= 8.0);
            }
            if (root.mode === "home") root.syncNavScrolled(false);
        }

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animMedium
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }

        ColumnLayout {
            id: homeCol
            width: homeScrollView.width
            spacing: 28

            Loader {
                visible: root.featuredSlides.length > 0
                active: root.mode === "home" && root.featuredSlides.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: root.heroHeight
                sourceComponent: heroSlideComponent
                onLoaded: {
                    root.homeHeroItem = item;
                    Qt.callLater(homeScrollView.snapHomeToTop);
                }
            }

            Item {
                visible: root.featuredSlides.length === 0
                Layout.preferredHeight: Math.max(68, Math.max(36, theme.sp(42)) + (Qt.platform.os === "osx" && root.width < 660 ? 50 : 24))
            }

            ColumnLayout {
                visible: appController.continueWatchingModel.count > 0
                Layout.fillWidth: true
                Layout.leftMargin: root.hPad
                Layout.rightMargin: root.hPad
                spacing: 16

                Text {
                    text: "Continue watching"
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyHeading
                    font.pixelSize: theme.sp(20)
                    font.weight: Font.DemiBold
                }

                Item {
                    Layout.fillWidth: true
                    Layout.topMargin: -root.rowCardHoverPad
                    Layout.leftMargin: -root.rowCardHoverPad
                    Layout.rightMargin: -root.rowCardHoverPad
                    Layout.preferredHeight: root.rowCardH + root.rowCardHoverPad * 2
                    clip: true

                    ListView {
                        id: cwList
                        anchors.fill: parent
                        anchors.leftMargin: root.rowCardHoverPad
                        anchors.rightMargin: root.rowCardHoverPad
                        orientation: ListView.Horizontal
                        spacing: root.colGap
                        cacheBuffer: 420
                        clip: false
                        activeFocusOnTab: root.mode === "home" && count > 0
                        model: root.mode === "home" ? appController.continueWatchingModel : null

                        onActiveFocusChanged: {
                            if (activeFocus) {
                                if (currentIndex < 0 && count > 0) currentIndex = 0;
                                root.ensureVisibleInHome(cwList);
                            }
                        }

                        Keys.onLeftPressed: {
                            if (currentIndex > 0) {
                                currentIndex -= 1;
                                cwNav.ensureIndexVisible(currentIndex, root.rowCardW, root.colGap);
                            }
                        }
                        Keys.onRightPressed: {
                            if (currentIndex + 1 < count) {
                                currentIndex += 1;
                                cwNav.ensureIndexVisible(currentIndex, root.rowCardW, root.colGap);
                            }
                        }
                        Keys.onUpPressed: {
                            if (root.homeHeroItem && root.featuredSlides.length > 0) {
                                homeScrollView.contentY = 0;
                                root.homeHeroItem.focusCta();
                            } else {
                                root.moveFocusToTopNav();
                            }
                        }
                        Keys.onDownPressed: {
                            if (!root.focusHorizontalList(homeMoviesList)) {
                                root.focusHorizontalList(homeShowsList);
                            }
                        }
                        Keys.onReturnPressed: if (currentItem) currentItem.activate()
                        Keys.onEnterPressed: if (currentItem) currentItem.activate()
                        Keys.onSpacePressed: if (currentItem) currentItem.activate()

                        delegate: Item {
                            id: cwDel
                            required property int index
                            required property int accountId
                            required property int torrentId
                            required property int fileId
                            required property string title
                            required property string mediaType
                            required property string showTitle
                            required property int seasonNumber
                            required property int episodeNumber
                            required property string episodeTitle
                            required property string posterUrl
                            required property int percent
                            required property bool upNext

                            width: root.rowCardW
                            height: root.rowCardH + root.rowCardHoverPad * 2

                            function activate() {
                                cwList.currentIndex = index;
                                appController.playContinueWatching(
                                    cwDel.accountId, cwDel.torrentId, cwDel.fileId, cwDel.mediaType,
                                    cwDel.title, cwDel.showTitle, cwDel.seasonNumber, cwDel.episodeNumber,
                                    cwDel.episodeTitle);
                            }

                            PosterCard {
                                anchors.verticalCenter: parent.verticalCenter
                                width: root.rowCardW
                                height: root.rowCardH
                                cardWidth: root.rowCardW
                                cardHeight: root.rowCardH
                                theme: root.theme
                                keyboardFocused: cwList.activeFocus && cwList.currentIndex === cwDel.index
                                title: cwDel.mediaType === "tv"
                                       ? (cwDel.showTitle + " · S" + cwDel.seasonNumber + "E" + cwDel.episodeNumber)
                                       : cwDel.title
                                subtitle: cwDel.episodeTitle
                                imageUrl: appController.thumbnailSource(cwDel.posterUrl, root.theme.radiusPoster, 178, 267)
                                showProgress: !cwDel.upNext && cwDel.percent > 0
                                progressPercent: cwDel.percent
                                badgeText: cwDel.upNext ? "UP NEXT" : ""
                                onClicked: cwDel.activate()
                            }
                        }
                    }

                    CarouselNavButtons {
                        id: cwNav
                        anchors.fill: parent
                        anchors.leftMargin: root.rowCardHoverPad
                        anchors.rightMargin: root.rowCardHoverPad
                        theme: root.theme
                        targetList: cwList
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: root.hPad
                Layout.rightMargin: root.hPad
                spacing: 16

                Text {
                    text: "Movies"
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyHeading
                    font.pixelSize: theme.sp(20)
                    font.weight: Font.DemiBold
                }

                Text {
                    visible: (appController.homeMovies || []).length === 0 && !appController.loadingLibrary
                    text: "No movies found in your library."
                    textFormat: Text.PlainText
                    color: theme.textMuted
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(14)
                }

                Item {
                    visible: (appController.homeMovies || []).length > 0
                    Layout.fillWidth: true
                    Layout.topMargin: -root.rowCardHoverPad
                    Layout.leftMargin: -root.rowCardHoverPad
                    Layout.rightMargin: -root.rowCardHoverPad
                    Layout.preferredHeight: root.rowCardH + root.rowCardHoverPad * 2
                    clip: true

                    ListView {
                        id: homeMoviesList
                        anchors.fill: parent
                        anchors.leftMargin: root.rowCardHoverPad
                        anchors.rightMargin: root.rowCardHoverPad
                        orientation: ListView.Horizontal
                        spacing: root.colGap
                        cacheBuffer: 420
                        clip: false
                        activeFocusOnTab: root.mode === "home" && count > 0
                        model: root.mode === "home" ? appController.homeMovies : []

                        onActiveFocusChanged: {
                            if (activeFocus) {
                                if (currentIndex < 0 && count > 0) currentIndex = 0;
                                root.ensureVisibleInHome(homeMoviesList);
                            }
                        }

                        Keys.onLeftPressed: {
                            if (currentIndex > 0) {
                                currentIndex -= 1;
                                hmNav.ensureIndexVisible(currentIndex, root.rowCardW, root.colGap);
                            }
                        }
                        Keys.onRightPressed: {
                            if (currentIndex + 1 < count) {
                                currentIndex += 1;
                                hmNav.ensureIndexVisible(currentIndex, root.rowCardW, root.colGap);
                            }
                        }
                        Keys.onUpPressed: {
                            if (!root.focusHorizontalList(cwList)) {
                                if (root.homeHeroItem && root.featuredSlides.length > 0) {
                                    homeScrollView.contentY = 0;
                                    root.homeHeroItem.focusCta();
                                } else {
                                    root.moveFocusToTopNav();
                                }
                            }
                        }
                        Keys.onDownPressed: root.focusHorizontalList(homeShowsList)
                        Keys.onReturnPressed: if (currentItem) currentItem.activate()
                        Keys.onEnterPressed: if (currentItem) currentItem.activate()
                        Keys.onSpacePressed: if (currentItem) currentItem.activate()

                        delegate: Item {
                            id: hmDel
                            required property int index
                            required property var modelData

                            width: root.rowCardW
                            height: root.rowCardH + root.rowCardHoverPad * 2

                            function activate() {
                                homeMoviesList.currentIndex = index;
                                root.openMovie(modelData.groupKey);
                            }

                            PosterCard {
                                anchors.verticalCenter: parent.verticalCenter
                                width: root.rowCardW
                                height: root.rowCardH
                                cardWidth: root.rowCardW
                                cardHeight: root.rowCardH
                                theme: root.theme
                                keyboardFocused: homeMoviesList.activeFocus && homeMoviesList.currentIndex === hmDel.index
                                title: hmDel.modelData.title || ""
                                subtitle: hmDel.modelData.year || ""
                                imageUrl: appController.thumbnailSource(hmDel.modelData.posterUrl || "", root.theme.radiusPoster, 178, 267)
                                showProgress: (hmDel.modelData.percent || 0) > 0
                                progressPercent: hmDel.modelData.percent || 0
                                badgeText: (hmDel.modelData.versionCount || 1) > 1 ? (hmDel.modelData.versionCount + " VERSIONS") : ""
                                onClicked: hmDel.activate()
                            }
                        }
                    }

                    CarouselNavButtons {
                        id: hmNav
                        anchors.fill: parent
                        anchors.leftMargin: root.rowCardHoverPad
                        anchors.rightMargin: root.rowCardHoverPad
                        theme: root.theme
                        targetList: homeMoviesList
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: root.hPad
                Layout.rightMargin: root.hPad
                spacing: 16

                Text {
                    text: "Shows"
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyHeading
                    font.pixelSize: theme.sp(20)
                    font.weight: Font.DemiBold
                }

                Text {
                    visible: (appController.homeShows || []).length === 0 && !appController.loadingLibrary
                    text: "No TV shows found in your library."
                    textFormat: Text.PlainText
                    color: theme.textMuted
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(14)
                }

                Item {
                    visible: (appController.homeShows || []).length > 0
                    Layout.fillWidth: true
                    Layout.topMargin: -root.rowCardHoverPad
                    Layout.leftMargin: -root.rowCardHoverPad
                    Layout.rightMargin: -root.rowCardHoverPad
                    Layout.preferredHeight: root.rowCardH + root.rowCardHoverPad * 2
                    clip: true

                    ListView {
                        id: homeShowsList
                        anchors.fill: parent
                        anchors.leftMargin: root.rowCardHoverPad
                        anchors.rightMargin: root.rowCardHoverPad
                        orientation: ListView.Horizontal
                        spacing: root.colGap
                        cacheBuffer: 420
                        clip: false
                        activeFocusOnTab: root.mode === "home" && count > 0
                        model: root.mode === "home" ? appController.homeShows : []

                        onActiveFocusChanged: {
                            if (activeFocus) {
                                if (currentIndex < 0 && count > 0) currentIndex = 0;
                                root.ensureVisibleInHome(homeShowsList);
                            }
                        }

                        Keys.onLeftPressed: {
                            if (currentIndex > 0) {
                                currentIndex -= 1;
                                hsNav.ensureIndexVisible(currentIndex, root.rowCardW, root.colGap);
                            }
                        }
                        Keys.onRightPressed: {
                            if (currentIndex + 1 < count) {
                                currentIndex += 1;
                                hsNav.ensureIndexVisible(currentIndex, root.rowCardW, root.colGap);
                            }
                        }
                        Keys.onUpPressed: {
                            if (!root.focusHorizontalList(homeMoviesList)) {
                                if (!root.focusHorizontalList(cwList)) {
                                    if (root.homeHeroItem && root.featuredSlides.length > 0) {
                                        homeScrollView.contentY = 0;
                                        root.homeHeroItem.focusCta();
                                    } else {
                                        root.moveFocusToTopNav();
                                    }
                                }
                            }
                        }
                        Keys.onReturnPressed: if (currentItem) currentItem.activate()
                        Keys.onEnterPressed: if (currentItem) currentItem.activate()
                        Keys.onSpacePressed: if (currentItem) currentItem.activate()

                        delegate: Item {
                            id: hsDel
                            required property int index
                            required property var modelData

                            width: root.rowCardW
                            height: root.rowCardH + root.rowCardHoverPad * 2

                            function activate() {
                                homeShowsList.currentIndex = index;
                                root.openShow(hsDel.modelData.showTitle || "", hsDel.modelData.startYear || "");
                            }

                            PosterCard {
                                anchors.verticalCenter: parent.verticalCenter
                                width: root.rowCardW
                                height: root.rowCardH
                                cardWidth: root.rowCardW
                                cardHeight: root.rowCardH
                                theme: root.theme
                                keyboardFocused: homeShowsList.activeFocus && homeShowsList.currentIndex === hsDel.index
                                title: hsDel.modelData.showTitle || ""
                                subtitle: (hsDel.modelData.seasonCount || 0) +
                                          ((hsDel.modelData.seasonCount || 0) === 1 ? " season" : " seasons")
                                imageUrl: appController.thumbnailSource(hsDel.modelData.posterUrl || "", root.theme.radiusPoster, 178, 267)
                                onClicked: hsDel.activate()
                            }
                        }
                    }

                    CarouselNavButtons {
                        id: hsNav
                        anchors.fill: parent
                        anchors.leftMargin: root.rowCardHoverPad
                        anchors.rightMargin: root.rowCardHoverPad
                        theme: root.theme
                        targetList: homeShowsList
                    }
                }
            }
        }
    }

    GridView {
        id: moviesGrid
        readonly property bool shown: root.mode === "movies"
        property bool stayAtTop: true
        property bool _snappingToTop: false
        property real _lastOriginY: 0
        opacity: shown ? 1.0 : 0.0
        visible: opacity > 0.01
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: root.hPad
        anchors.rightMargin: Math.max(0, root.hPad - root.colGap)
        clip: false
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 420
        activeFocusOnTab: moviesGrid.shown && moviesGrid.count > 0 && (root.moviesFiltered || root.featuredSlides.length === 0)
        keyNavigationEnabled: false

        function snapToTopIfPinned() {
            if (stayAtTop && !dragging && !moving) {
                _snappingToTop = true;
                positionViewAtBeginning();
                _snappingToTop = false;
            }
            _lastOriginY = originY;
        }

        Component.onCompleted: {
            _lastOriginY = originY;
            Qt.callLater(snapToTopIfPinned);
        }
        onCountChanged: Qt.callLater(snapToTopIfPinned)
        onOriginYChanged: {
            if (stayAtTop && !dragging && !moving) {
                Qt.callLater(snapToTopIfPinned);
            } else {
                _lastOriginY = originY;
            }
            if (root.mode === "movies") root.syncNavScrolled(false);
        }
        onContentYChanged: {
            if (!_snappingToTop && (dragging || moving) && Math.abs(originY - _lastOriginY) < 1.0) {
                stayAtTop = (contentY <= originY + 8.0);
            }
            if (root.mode === "movies") root.syncNavScrolled(false);
        }
        onHeightChanged: Qt.callLater(snapToTopIfPinned)

        readonly property int targetCardW: Math.round(178 * theme.uiScale)
        readonly property int cols: Math.max(2, Math.floor(width / (targetCardW + root.colGap)))
        cellWidth: width > 0 ? Math.floor(width / cols) : (targetCardW + root.colGap)
        readonly property real cardW: Math.max(104, cellWidth - root.colGap)
        readonly property real cardH: Math.round(cardW * 1.5)
        cellHeight: cardH + root.colGap

        model: root.mode === "movies" ? appController.moviesModel : null

        onActiveFocusChanged: {
            if (activeFocus && currentIndex < 0 && count > 0) {
                currentIndex = 0;
            }
        }
        Keys.onPressed: function(event) {
            root.handleGridKeyPress(
                moviesGrid, root.moviesFiltered, root.moviesHeroItem, event,
                function(idx) {
                    var m = appController.moviesModel.get(idx);
                    if (m && m.groupKey) root.openMovie(m.groupKey);
                });
        }

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animMedium
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }

        header: Item {
            width: moviesGrid.width
            height: moviesHeaderCol.implicitHeight + 16

            ColumnLayout {
                id: moviesHeaderCol
                width: parent.width
                spacing: 24

                Item {
                    visible: root.featuredSlides.length > 0 && !root.moviesFiltered
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.heroHeight

                    Loader {
                        x: -root.hPad
                        width: root.width
                        height: parent.height
                        active: root.mode === "movies" && root.featuredSlides.length > 0 && !root.moviesFiltered
                        sourceComponent: heroSlideComponent
                        onLoaded: {
                            root.moviesHeroItem = item;
                            Qt.callLater(moviesGrid.snapToTopIfPinned);
                        }
                    }
                }

                Item {
                    visible: root.featuredSlides.length === 0 || root.moviesFiltered
                    Layout.preferredHeight: Math.max(68, Math.max(36, theme.sp(42)) + (Qt.platform.os === "osx" && root.width < 660 ? 50 : 24))
                }

                Text {
                    text: root.moviesFiltered
                          ? ("Results for \"" + appController.moviesModel.searchQuery + "\" (" + appController.moviesModel.count + ")")
                          : "Movies"
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyHeading
                    font.pixelSize: theme.sp(20)
                    font.weight: Font.DemiBold
                }

                Text {
                    visible: appController.moviesModel.count === 0 && !appController.loadingLibrary
                    text: root.moviesFiltered ? "No movies match your search." : "No movies found in your library."
                    textFormat: Text.PlainText
                    color: theme.textMuted
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(14)
                }
            }
        }

        footer: Item { height: 48 }

        delegate: Item {
            id: mgDel
            required property int index
            required property string groupKey
            required property string title
            required property string year
            required property string posterUrl
            required property int versionCount
            required property int percent

            width: moviesGrid.cellWidth
            height: moviesGrid.cellHeight

            PosterCard {
                width: moviesGrid.cardW
                height: moviesGrid.cardH
                cardWidth: moviesGrid.cardW
                cardHeight: moviesGrid.cardH
                theme: root.theme
                keyboardFocused: moviesGrid.activeFocus &&
                                 !(root.moviesHeroItem && root.moviesHeroItem.ctaActiveFocus) &&
                                 moviesGrid.currentIndex === mgDel.index
                title: mgDel.title
                subtitle: mgDel.year
                imageUrl: appController.thumbnailSource(mgDel.posterUrl, root.theme.radiusPoster, 178, 267)
                showProgress: mgDel.percent > 0
                progressPercent: mgDel.percent
                badgeText: mgDel.versionCount > 1 ? (mgDel.versionCount + " VERSIONS") : ""
                onClicked: {
                    moviesGrid.currentIndex = mgDel.index;
                    root.openMovie(mgDel.groupKey);
                }
            }
        }
    }

    GridView {
        id: showsGrid
        readonly property bool shown: root.mode === "shows"
        property bool stayAtTop: true
        property bool _snappingToTop: false
        property real _lastOriginY: 0
        opacity: shown ? 1.0 : 0.0
        visible: opacity > 0.01
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: root.hPad
        anchors.rightMargin: Math.max(0, root.hPad - root.colGap)
        clip: false
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 420
        activeFocusOnTab: showsGrid.shown && showsGrid.count > 0 && (root.showsFiltered || root.featuredSlides.length === 0)
        keyNavigationEnabled: false

        function snapToTopIfPinned() {
            if (stayAtTop && !dragging && !moving) {
                _snappingToTop = true;
                positionViewAtBeginning();
                _snappingToTop = false;
            }
            _lastOriginY = originY;
        }

        Component.onCompleted: {
            _lastOriginY = originY;
            Qt.callLater(snapToTopIfPinned);
        }
        onCountChanged: Qt.callLater(snapToTopIfPinned)
        onOriginYChanged: {
            if (stayAtTop && !dragging && !moving) {
                Qt.callLater(snapToTopIfPinned);
            } else {
                _lastOriginY = originY;
            }
            if (root.mode === "shows") root.syncNavScrolled(false);
        }
        onContentYChanged: {
            if (!_snappingToTop && (dragging || moving) && Math.abs(originY - _lastOriginY) < 1.0) {
                stayAtTop = (contentY <= originY + 8.0);
            }
            if (root.mode === "shows") root.syncNavScrolled(false);
        }
        onHeightChanged: Qt.callLater(snapToTopIfPinned)

        readonly property int targetCardW: Math.round(178 * theme.uiScale)
        readonly property int cols: Math.max(2, Math.floor(width / (targetCardW + root.colGap)))
        cellWidth: width > 0 ? Math.floor(width / cols) : (targetCardW + root.colGap)
        readonly property real cardW: Math.max(104, cellWidth - root.colGap)
        readonly property real cardH: Math.round(cardW * 1.5)
        cellHeight: cardH + root.colGap

        model: root.mode === "shows" ? appController.tvShowsModel : null

        onActiveFocusChanged: {
            if (activeFocus && currentIndex < 0 && count > 0) {
                currentIndex = 0;
            }
        }
        Keys.onPressed: function(event) {
            root.handleGridKeyPress(
                showsGrid, root.showsFiltered, root.showsHeroItem, event,
                function(idx) {
                    var s = appController.tvShowsModel.get(idx);
                    if (s && s.showTitle) root.openShow(s.showTitle, s.startYear || "");
                });
        }

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animMedium
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }

        header: Item {
            width: showsGrid.width
            height: showsHeaderCol.implicitHeight + 16

            ColumnLayout {
                id: showsHeaderCol
                width: parent.width
                spacing: 24

                Item {
                    visible: root.featuredSlides.length > 0 && !root.showsFiltered
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.heroHeight

                    Loader {
                        x: -root.hPad
                        width: root.width
                        height: parent.height
                        active: root.mode === "shows" && root.featuredSlides.length > 0 && !root.showsFiltered
                        sourceComponent: heroSlideComponent
                        onLoaded: {
                            root.showsHeroItem = item;
                            Qt.callLater(showsGrid.snapToTopIfPinned);
                        }
                    }
                }

                Item {
                    visible: root.featuredSlides.length === 0 || root.showsFiltered
                    Layout.preferredHeight: Math.max(68, Math.max(36, theme.sp(42)) + (Qt.platform.os === "osx" && root.width < 660 ? 50 : 24))
                }

                Text {
                    text: root.showsFiltered
                          ? ("Results for \"" + appController.tvShowsModel.searchQuery + "\" (" + appController.tvShowsModel.count + ")")
                          : "TV Shows"
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyHeading
                    font.pixelSize: theme.sp(20)
                    font.weight: Font.DemiBold
                }

                Text {
                    visible: appController.tvShowsModel.count === 0 && !appController.loadingLibrary
                    text: root.showsFiltered ? "No TV shows match your search." : "No TV shows found in your library."
                    textFormat: Text.PlainText
                    color: theme.textMuted
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(14)
                }
            }
        }

        footer: Item { height: 48 }

        delegate: Item {
            id: sgDel
            required property int index
            required property string showTitle
            required property string posterUrl
            required property int seasonCount
            required property string startYear

            width: showsGrid.cellWidth
            height: showsGrid.cellHeight

            PosterCard {
                width: showsGrid.cardW
                height: showsGrid.cardH
                cardWidth: showsGrid.cardW
                cardHeight: showsGrid.cardH
                theme: root.theme
                keyboardFocused: showsGrid.activeFocus &&
                                 !(root.showsHeroItem && root.showsHeroItem.ctaActiveFocus) &&
                                 showsGrid.currentIndex === sgDel.index
                title: sgDel.showTitle
                subtitle: sgDel.seasonCount + (sgDel.seasonCount === 1 ? " season" : " seasons")
                imageUrl: appController.thumbnailSource(sgDel.posterUrl, root.theme.radiusPoster, 178, 267)
                onClicked: {
                    showsGrid.currentIndex = sgDel.index;
                    root.openShow(sgDel.showTitle, sgDel.startYear);
                }
            }
        }
    }
}
