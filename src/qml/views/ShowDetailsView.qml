import QtQuick
import QtQuick.Effects
import QtQuick.Layouts
import "../components"

Item {
    id: root
    required property var theme
    required property var appController
    property bool macTitlebarOverlay: false
    readonly property real backdropHeight: Math.max(
        460, Math.min(Math.round(root.width * 9 / 16), Math.max(root.height * 0.72, 540), 680))

    property int selectedEpisodeIndex: -1
    property bool seasonMenuOpen: false

    signal backRequested()
    signal selectVersionRequested(string title, var versions, var episodeMeta)

    Connections {
        target: appController
        function onSelectedShowChanged() {
            root.selectedEpisodeIndex = -1;
            root.seasonMenuOpen = false;
            episodeCarousel.contentX = 0;
            scroller.contentY = 0;
        }
    }

    Connections {
        target: appController.episodesModel
        function onActiveSeasonChanged() {
            root.selectedEpisodeIndex = appController.episodesModel.count > 0 ? 0 : -1;
            episodeCarousel.contentX = 0;
        }
    }

    readonly property var activeEpisode: {
        if (selectedEpisodeIndex < 0 || selectedEpisodeIndex >= appController.episodesModel.count) {
            return null;
        }
        return appController.episodesModel.get(selectedEpisodeIndex);
    }

    onSelectedEpisodeIndexChanged: {
        epHeroFade.restart();
        if (selectedEpisodeIndex >= 0) {
            epCarouselNav.ensureIndexVisible(selectedEpisodeIndex, Math.round(300 * theme.uiScale), theme.sp(28));
        }
    }

    function focusPrimary() {
        scroller.contentY = 0;
        if (root.activeEpisode) playEpBtn.forceActiveFocus();
        else seasonTrigger.forceActiveFocus();
    }

    function triggerPlayEpisode(idx) {
        if (idx < 0 || idx >= appController.episodesModel.count) return;
        var ep = appController.episodesModel.get(idx);
        if (!ep || ep.accountId === undefined) return;
        var versions = appController.episodeVersionsForRow(idx);
        if (versions.length > 1) {
            var epCode = "S" + ep.seasonNumber + "E" + ep.episodeNumber;
            var title = appController.selectedShowTitle + " · " + epCode +
                        (ep.episodeTitle && ep.episodeTitle.length > 0 ? " · " + ep.episodeTitle : "");
            root.selectVersionRequested(title, versions, {
                showTitle: appController.selectedShowTitle,
                seasonNumber: ep.seasonNumber,
                episodeNumber: ep.episodeNumber,
                episodeTitle: ep.episodeTitle || ""
            });
        } else {
            appController.playEpisode(
                ep.accountId, ep.torrentId, ep.fileId,
                appController.selectedShowTitle,
                ep.seasonNumber, ep.episodeNumber, ep.episodeTitle);
        }
    }

    Rectangle {
        anchors.fill: parent
        color: theme.bgCanvas
    }

    Flickable {
        id: scroller
        anchors.fill: parent
        contentWidth: width
        contentHeight: mainCol.implicitHeight + 56
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        ColumnLayout {
            id: mainCol
            width: scroller.width
            spacing: 24

            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: root.backdropHeight

                Image {
                    id: backdropRaw
                    anchors.fill: parent
                    source: appController.thumbnailSource(appController.selectedShowBackdropUrl || appController.selectedShowPosterUrl)
                    fillMode: Image.PreserveAspectCrop
                    verticalAlignment: Image.AlignTop
                    asynchronous: true
                    sourceSize: Qt.size(1920, 1080)
                    visible: false
                }

                MultiEffect {
                    source: backdropRaw
                    anchors.fill: backdropRaw
                    blurEnabled: true
                    blurMax: 32
                    blur: 0.35
                    autoPaddingEnabled: false
                    opacity: backdropRaw.status === Image.Ready ? 1.0 : 0.0
                    visible: opacity > 0.01
                    Behavior on opacity {
                        NumberAnimation {
                            duration: 280
                            easing.type: Easing.BezierSpline
                            easing.bezierCurve: theme.curveStandard
                        }
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "#59000000" }
                        GradientStop { position: 0.65; color: "#99000000" }
                        GradientStop { position: 1.0; color: theme.bgCanvas }
                    }
                }

                Rectangle {
                    id: backPill
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.topMargin: root.macTitlebarOverlay ? 44 : 24
                    anchors.leftMargin: 24
                    implicitWidth: backRow.implicitWidth + 24
                    implicitHeight: Math.max(32, theme.sp(36))
                    radius: implicitHeight / 2
                    color: backHover.containsMouse ? "#CC202023" : "#99141416"
                    border.color: backPill.activeFocus ? "#FFFFFF" : theme.surfaceDialogBorder
                    border.width: backPill.activeFocus ? 2 : 1
                    scale: backHover.pressed ? 0.96 : 1.0
                    activeFocusOnTab: true

                    function activate() {
                        if (root.activeEpisode) {
                            root.selectedEpisodeIndex = -1;
                        } else {
                            root.backRequested();
                        }
                    }

                    Keys.onDownPressed: {
                        if (root.activeEpisode) playEpBtn.forceActiveFocus();
                        else seasonTrigger.forceActiveFocus();
                    }
                    Keys.onReturnPressed: activate()
                    Keys.onEnterPressed: activate()
                    Keys.onSpacePressed: activate()

                    Behavior on color { ColorAnimation { duration: theme.animFast } }
                    Behavior on scale {
                        NumberAnimation {
                            duration: theme.animFast
                            easing.type: Easing.BezierSpline
                            easing.bezierCurve: theme.curveMicro
                        }
                    }

                    RowLayout {
                        id: backRow
                        anchors.centerIn: parent
                        spacing: 6
                        MaterialIcon {
                            icon: "arrow_back"
                            size: 16
                            scaleFactor: theme.uiScale
                            color: theme.textPrimary
                        }
                        Text {
                            text: root.activeEpisode ? "Series Overview" : "Back"
                            textFormat: Text.PlainText
                            color: theme.textPrimary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(13)
                            font.weight: Font.DemiBold
                        }
                    }

                    MouseArea {
                        id: backHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: backPill.activate()
                    }
                }

                Rectangle {
                    visible: root.activeEpisode !== null && root.selectedEpisodeIndex > 0
                    anchors.left: parent.left
                    anchors.leftMargin: 24
                    anchors.verticalCenter: parent.verticalCenter
                    width: 48
                    height: 48
                    radius: 24
                    color: prevHeroHover.containsMouse ? "#4DFFFFFF" : "transparent"

                    Behavior on color { ColorAnimation { duration: theme.animFast } }

                    MaterialIcon {
                        anchors.centerIn: parent
                        icon: "chevron_left"
                        size: 32
                        scaleFactor: theme.uiScale
                        color: theme.textPrimary
                    }

                    MouseArea {
                        id: prevHeroHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.selectedEpisodeIndex -= 1
                    }
                }

                RowLayout {
                    id: showHeroRow
                    anchors.centerIn: parent
                    anchors.verticalCenterOffset: 8
                    width: Math.min(parent.width - (root.width < 760 ? 48 : 140), theme.sp(960))
                    spacing: root.width < 760 ? 22 : theme.sp(48)

                    property real animShiftY: 0.0
                    ParallelAnimation {
                        id: epHeroFade
                        NumberAnimation {
                            target: showHeroRow
                            property: "opacity"
                            from: 0.35
                            to: 1.0
                            duration: theme.animMedium
                            easing.type: Easing.BezierSpline
                            easing.bezierCurve: theme.curveEnter
                        }
                        NumberAnimation {
                            target: showHeroRow
                            property: "animShiftY"
                            from: 8
                            to: 0
                            duration: theme.animMedium
                            easing.type: Easing.BezierSpline
                            easing.bezierCurve: theme.curveEnter
                        }
                    }
                    transform: Translate { y: showHeroRow.animShiftY }

                    Rectangle {
                        Layout.preferredWidth: root.activeEpisode
                                               ? (root.width < 820 ? theme.sp(260) : theme.sp(460))
                                               : (root.width < 820 ? theme.sp(168) : theme.sp(258))
                        Layout.preferredHeight: root.activeEpisode
                                                ? (root.width < 820 ? theme.sp(146) : theme.sp(260))
                                                : (root.width < 820 ? theme.sp(252) : theme.sp(387))
                        radius: 22
                        color: theme.surfaceElevated

                        Behavior on Layout.preferredWidth {
                            NumberAnimation {
                                duration: theme.animMedium
                                easing.type: Easing.BezierSpline
                                easing.bezierCurve: theme.curveEnter
                            }
                        }
                        Behavior on Layout.preferredHeight {
                            NumberAnimation {
                                duration: theme.animMedium
                                easing.type: Easing.BezierSpline
                                easing.bezierCurve: theme.curveEnter
                            }
                        }

                        RoundedImage {
                            anchors.fill: parent
                            radius: 22
                            verticalAlignment: root.activeEpisode ? Image.AlignTop : Image.AlignVCenter
                            source: appController.thumbnailSource(
                                root.activeEpisode
                                ? (root.activeEpisode.stillUrl || appController.selectedShowBackdropUrl || appController.selectedShowPosterUrl)
                                : appController.selectedShowPosterUrl,
                                22,
                                root.activeEpisode ? 460 : 258,
                                root.activeEpisode ? 260 : 387)
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Text {
                            Layout.fillWidth: true
                            text: root.activeEpisode
                                  ? ("Season " + root.activeEpisode.seasonNumber + " - Episode " + root.activeEpisode.episodeNumber)
                                  : appController.selectedShowTitle
                            textFormat: Text.PlainText
                            color: theme.textPrimary
                            font.family: theme.fontFamilyHeading
                            font.pixelSize: root.activeEpisode ? theme.sp(24) : theme.sp(38)
                            font.bold: true
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            objectName: "episodeMetaText"
                            visible: root.activeEpisode && root.activeEpisode.episodeTitle.length > 0
                            Layout.fillWidth: true
                            text: root.activeEpisode ? root.activeEpisode.episodeTitle : ""
                            textFormat: Text.PlainText
                            color: theme.textSecondary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(18)
                            font.weight: Font.DemiBold
                        }

                        Text {
                            visible: !root.activeEpisode && appController.selectedShowYear.length > 0
                            text: appController.selectedShowYear
                            textFormat: Text.PlainText
                            color: theme.textSecondary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(20)
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.maximumWidth: theme.sp(420)
                            text: root.activeEpisode
                                  ? (root.activeEpisode.episodeOverview || root.activeEpisode.filename)
                                  : appController.selectedShowOverview
                            textFormat: Text.PlainText
                            color: theme.textPrimary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(16)
                            lineHeight: 1.35
                            wrapMode: Text.WordWrap
                            maximumLineCount: 6
                            elide: Text.ElideRight
                        }

                        Text {
                            visible: !root.activeEpisode && appController.selectedShowSeasons.length > 0
                            text: appController.selectedShowSeasons.length +
                                  (appController.selectedShowSeasons.length === 1 ? " season" : " seasons")
                            textFormat: Text.PlainText
                            color: theme.textPrimary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(20)
                            font.weight: Font.DemiBold
                        }

                        RowLayout {
                            visible: root.activeEpisode !== null
                            spacing: 16
                            Layout.topMargin: 8

                            Rectangle {
                                id: playEpBtn
                                implicitWidth: playEpRow.implicitWidth + 36
                                implicitHeight: Math.max(40, theme.sp(44))
                                radius: implicitHeight / 2
                                color: playEpHover.containsMouse ? "#E8E8EE" : theme.primaryCtaBg
                                scale: playEpHover.pressed ? 0.96 : (playEpBtn.activeFocus ? 1.03 : 1.0)
                                activeFocusOnTab: root.activeEpisode !== null

                                Rectangle {
                                    visible: playEpBtn.activeFocus
                                    anchors.fill: parent
                                    anchors.margins: -3
                                    radius: parent.radius + 3
                                    color: "transparent"
                                    border.color: "#FFFFFF"
                                    border.width: 2
                                }

                                function playActive() {
                                    root.triggerPlayEpisode(root.selectedEpisodeIndex);
                                }

                                Keys.onUpPressed: backPill.forceActiveFocus()
                                Keys.onDownPressed: seasonTrigger.forceActiveFocus()
                                Keys.onLeftPressed: if (root.selectedEpisodeIndex > 0) root.selectedEpisodeIndex -= 1
                                Keys.onRightPressed: if (root.selectedEpisodeIndex + 1 < appController.episodesModel.count) root.selectedEpisodeIndex += 1
                                Keys.onReturnPressed: playActive()
                                Keys.onEnterPressed: playActive()
                                Keys.onSpacePressed: playActive()

                                Behavior on color { ColorAnimation { duration: theme.animFast } }
                                Behavior on scale {
                                    NumberAnimation {
                                        duration: theme.animFast
                                        easing.type: Easing.BezierSpline
                                        easing.bezierCurve: theme.curveMicro
                                    }
                                }

                                RowLayout {
                                    id: playEpRow
                                    anchors.centerIn: parent
                                    spacing: 8
                                    MaterialIcon {
                                        icon: "play_arrow"
                                        size: 20
                                        scaleFactor: theme.uiScale
                                        color: theme.primaryCtaFg
                                    }
                                    Text {
                                        text: root.activeEpisode && root.activeEpisode.versionCount > 1
                                              ? "Play Episode (" + root.activeEpisode.versionCount + ")"
                                              : "Play Episode"
                                        textFormat: Text.PlainText
                                        color: theme.primaryCtaFg
                                        font.family: theme.fontFamilyBody
                                        font.pixelSize: theme.sp(16)
                                        font.weight: Font.Medium
                                    }
                                }

                                MouseArea {
                                    id: playEpHover
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: playEpBtn.playActive()
                                }
                            }

                            Rectangle {
                                visible: Boolean(root.activeEpisode &&
                                                 root.activeEpisode.versionCount === 1 &&
                                                 root.activeEpisode.sizeFormatted &&
                                                 root.activeEpisode.sizeFormatted.length > 0)
                                implicitWidth: episodeFileSizeText.implicitWidth + 24
                                implicitHeight: Math.max(32, theme.sp(34))
                                radius: implicitHeight / 2
                                color: "#1AFFFFFF"
                                border.color: "#40FFFFFF"
                                border.width: 1

                                Text {
                                    id: episodeFileSizeText
                                    objectName: "episodeFileSizeText"
                                    anchors.centerIn: parent
                                    text: root.activeEpisode ? (root.activeEpisode.sizeFormatted || "") : ""
                                    textFormat: Text.PlainText
                                    color: theme.textSecondary
                                    font.family: theme.fontFamilyBody
                                    font.pixelSize: theme.sp(13)
                                    font.weight: Font.Medium
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    visible: root.activeEpisode !== null &&
                             root.selectedEpisodeIndex + 1 < appController.episodesModel.count
                    anchors.right: parent.right
                    anchors.rightMargin: 24
                    anchors.verticalCenter: parent.verticalCenter
                    width: 48
                    height: 48
                    radius: 24
                    color: nextHeroHover.containsMouse ? "#4DFFFFFF" : "transparent"

                    Behavior on color { ColorAnimation { duration: theme.animFast } }

                    MaterialIcon {
                        anchors.centerIn: parent
                        icon: "chevron_right"
                        size: 32
                        scaleFactor: theme.uiScale
                        color: theme.textPrimary
                    }

                    MouseArea {
                        id: nextHeroHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.selectedEpisodeIndex += 1
                    }
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.leftMargin: root.width < 680 ? 20 : theme.sp(59)
                Layout.rightMargin: root.width < 680 ? 20 : theme.sp(59)
                Layout.preferredHeight: Math.round(166 * theme.uiScale) + 104

                Item {
                    id: epRowContainer
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.topMargin: 56
                    height: Math.round(166 * theme.uiScale) + 8

                    ListView {
                        id: episodeCarousel
                        anchors.fill: parent
                        orientation: ListView.Horizontal
                        spacing: theme.sp(28)
                        cacheBuffer: 420
                        clip: true
                        activeFocusOnTab: count > 0
                        model: appController.episodesModel

                        onActiveFocusChanged: {
                            if (activeFocus) {
                                if (root.selectedEpisodeIndex < 0 && count > 0) root.selectedEpisodeIndex = 0;
                                scroller.contentY = Math.max(0, scroller.contentHeight - scroller.height);
                            }
                        }

                        Keys.onLeftPressed: {
                            if (root.selectedEpisodeIndex > 0) root.selectedEpisodeIndex -= 1;
                            else if (root.selectedEpisodeIndex < 0 && count > 0) root.selectedEpisodeIndex = 0;
                        }
                        Keys.onRightPressed: {
                            if (root.selectedEpisodeIndex < 0 && count > 0) root.selectedEpisodeIndex = 0;
                            else if (root.selectedEpisodeIndex + 1 < count) root.selectedEpisodeIndex += 1;
                        }
                        function playSelectedOrFirst() {
                            if (root.selectedEpisodeIndex < 0 && count > 0) {
                                root.selectedEpisodeIndex = 0;
                            }
                            root.triggerPlayEpisode(root.selectedEpisodeIndex);
                        }

                        Keys.onUpPressed: seasonTrigger.forceActiveFocus()
                        Keys.onReturnPressed: playSelectedOrFirst()
                        Keys.onEnterPressed: playSelectedOrFirst()
                        Keys.onSpacePressed: playSelectedOrFirst()

                        delegate: Item {
                            id: epDel
                            required property int index
                            required property int accountId
                            required property int torrentId
                            required property int fileId
                            required property int seasonNumber
                            required property int episodeNumber
                            required property string episodeTitle
                            required property string stillUrl
                            required property int percent

                            readonly property bool isSelected: epDel.index === root.selectedEpisodeIndex
                            readonly property bool isFocusedCard: episodeCarousel.activeFocus && (epDel.isSelected || (root.selectedEpisodeIndex < 0 && epDel.index === 0))

                            width: Math.round(300 * theme.uiScale)
                            height: Math.round(166 * theme.uiScale)

                            Rectangle {
                                anchors.fill: parent
                                radius: theme.radiusCard
                                color: theme.surfaceElevated
                            }

                            Image {
                                anchors.fill: parent
                                source: appController.thumbnailSource(
                                    epDel.stillUrl.length > 0 ? epDel.stillUrl : appController.selectedShowBackdropUrl,
                                    theme.radiusCard, 300, 166)
                                fillMode: Image.PreserveAspectCrop
                                verticalAlignment: Image.AlignTop
                                asynchronous: true
                                opacity: status === Image.Ready
                                         ? (epCardHover.containsMouse || epDel.isSelected ? 0.94 : 0.74)
                                         : 0.0
                                visible: opacity > 0.01
                                Behavior on opacity {
                                    NumberAnimation {
                                        duration: theme.animMedium
                                        easing.type: Easing.BezierSpline
                                        easing.bezierCurve: theme.curveStandard
                                    }
                                }
                            }

                            Rectangle {
                                anchors.fill: parent
                                topLeftRadius: 0
                                topRightRadius: 0
                                bottomLeftRadius: theme.radiusCard
                                bottomRightRadius: theme.radiusCard
                                gradient: Gradient {
                                    GradientStop { position: 0.35; color: "transparent" }
                                    GradientStop { position: 1.0; color: "#CC000000" }
                                }
                            }

                            Rectangle {
                                anchors.centerIn: parent
                                width: 40
                                height: 40
                                radius: 20
                                color: "#80000000"
                                border.color: "#80FFFFFF"
                                border.width: 1
                                scale: epCardHover.containsMouse ? 1.08 : 1.0

                                Behavior on scale {
                                    NumberAnimation {
                                        duration: theme.animFast
                                        easing.type: Easing.BezierSpline
                                        easing.bezierCurve: theme.curveMicro
                                    }
                                }

                                MaterialIcon {
                                    anchors.centerIn: parent
                                    icon: "play_arrow"
                                    size: 22
                                    color: "#FFFFFF"
                                }
                            }

                            Text {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: epProgTrack.visible ? epProgTrack.top : parent.bottom
                                anchors.leftMargin: 18
                                anchors.rightMargin: 18
                                anchors.bottomMargin: epProgTrack.visible ? 8 : 14
                                text: "Episode " + epDel.episodeNumber + (epDel.episodeTitle.length > 0 ? " · " + epDel.episodeTitle : "")
                                textFormat: Text.PlainText
                                color: theme.textPrimary
                                font.family: theme.fontFamilyBody
                                font.pixelSize: theme.sp(15)
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }

                            Rectangle {
                                id: epProgTrack
                                visible: epDel.percent > 0
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.leftMargin: 18
                                anchors.rightMargin: 18
                                anchors.bottomMargin: 10
                                height: 4
                                radius: 2
                                color: "#4DFFFFFF"

                                Rectangle {
                                    height: parent.height
                                    width: parent.width * Math.max(0.0, Math.min(1.0, epDel.percent / 100.0))
                                    radius: 2
                                    color: theme.accent
                                }
                            }

                            Rectangle {
                                anchors.fill: parent
                                radius: theme.radiusCard
                                color: "transparent"
                                border.color: epDel.isFocusedCard ? "#FFFFFF" : (epDel.isSelected ? theme.cardSelectedBorder : theme.cardBorder)
                                border.width: epDel.isFocusedCard || epDel.isSelected ? 3 : 1

                                MouseArea {
                                    id: epCardHover
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.selectedEpisodeIndex = epDel.index;
                                        episodeCarousel.forceActiveFocus();
                                    }
                                    onDoubleClicked: {
                                        root.selectedEpisodeIndex = epDel.index;
                                        root.triggerPlayEpisode(epDel.index);
                                    }
                                }
                            }
                        }
                    }

                    CarouselNavButtons {
                        id: epCarouselNav
                        anchors.fill: parent
                        theme: root.theme
                        targetList: episodeCarousel
                        outerFlickable: scroller
                        allowVerticalWheelFallback: true
                    }
                }

                Item {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    width: Math.max(180, theme.sp(216))
                    z: 20

                    Rectangle {
                        id: seasonTrigger
                        width: parent.width
                        height: Math.max(38, theme.sp(44))
                        radius: theme.radiusDropdown
                        color: theme.surfaceElevated
                        border.color: seasonTrigger.activeFocus ? "#FFFFFF" : (root.seasonMenuOpen ? theme.surfaceBorderStrong : theme.surfaceBorder)
                        border.width: seasonTrigger.activeFocus ? 2 : 1
                        activeFocusOnTab: true

                        Keys.onUpPressed: {
                            if (root.activeEpisode) playEpBtn.forceActiveFocus();
                            else backPill.forceActiveFocus();
                        }
                        Keys.onDownPressed: {
                            if (root.seasonMenuOpen && seasonRep.count > 0) {
                                var list = appController.selectedShowSeasons || [];
                                var idx = list.indexOf(appController.episodesModel.activeSeason);
                                var target = seasonRep.itemAt(idx >= 0 ? idx : 0);
                                if (target) target.forceActiveFocus();
                            } else {
                                episodeCarousel.forceActiveFocus();
                            }
                        }
                        Keys.onReturnPressed: {
                            root.seasonMenuOpen = !root.seasonMenuOpen;
                            if (root.seasonMenuOpen && seasonRep.count > 0) {
                                var list = appController.selectedShowSeasons || [];
                                var idx = list.indexOf(appController.episodesModel.activeSeason);
                                var target = seasonRep.itemAt(idx >= 0 ? idx : 0);
                                if (target) target.forceActiveFocus();
                            }
                        }
                        Keys.onEnterPressed: {
                            root.seasonMenuOpen = !root.seasonMenuOpen;
                            if (root.seasonMenuOpen && seasonRep.count > 0) {
                                var list = appController.selectedShowSeasons || [];
                                var idx = list.indexOf(appController.episodesModel.activeSeason);
                                var target = seasonRep.itemAt(idx >= 0 ? idx : 0);
                                if (target) target.forceActiveFocus();
                            }
                        }
                        Keys.onSpacePressed: {
                            root.seasonMenuOpen = !root.seasonMenuOpen;
                            if (root.seasonMenuOpen && seasonRep.count > 0) {
                                var list = appController.selectedShowSeasons || [];
                                var idx = list.indexOf(appController.episodesModel.activeSeason);
                                var target = seasonRep.itemAt(idx >= 0 ? idx : 0);
                                if (target) target.forceActiveFocus();
                            }
                        }
                        Keys.onLeftPressed: {
                            var list = appController.selectedShowSeasons || [];
                            var idx = list.indexOf(appController.episodesModel.activeSeason);
                            if (idx > 0) appController.episodesModel.activeSeason = list[idx - 1];
                        }
                        Keys.onRightPressed: {
                            var list = appController.selectedShowSeasons || [];
                            var idx = list.indexOf(appController.episodesModel.activeSeason);
                            if (idx >= 0 && idx + 1 < list.length) appController.episodesModel.activeSeason = list[idx + 1];
                        }
                        Keys.onEscapePressed: function(event) {
                            if (root.seasonMenuOpen) {
                                event.accepted = true;
                                root.seasonMenuOpen = false;
                            }
                        }

                        Text {
                            anchors.left: parent.left
                            anchors.leftMargin: 15
                            anchors.verticalCenter: parent.verticalCenter
                            text: "Season " + appController.episodesModel.activeSeason
                            textFormat: Text.PlainText
                            color: theme.textPrimary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(16)
                            font.weight: Font.DemiBold
                        }

                        MaterialIcon {
                            anchors.right: parent.right
                            anchors.rightMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            icon: "keyboard_arrow_down"
                            size: 20
                            scaleFactor: theme.uiScale
                            color: theme.textPrimary
                            rotation: root.seasonMenuOpen ? 180 : 0
                            Behavior on rotation {
                                NumberAnimation {
                                    duration: theme.animFast
                                    easing.type: Easing.BezierSpline
                                    easing.bezierCurve: theme.curveMicro
                                }
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.seasonMenuOpen = !root.seasonMenuOpen
                        }
                    }

                    Rectangle {
                        opacity: (root.seasonMenuOpen && appController.selectedShowSeasons.length > 0) ? 1.0 : 0.0
                        visible: opacity > 0.01
                        anchors.top: seasonTrigger.bottom
                        anchors.topMargin: 8
                        anchors.left: parent.left
                        width: parent.width
                        implicitHeight: Math.min(230, seasonMenuCol.implicitHeight + 16)
                        radius: theme.radiusOption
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
                        transform: Translate {
                            y: root.seasonMenuOpen ? 0 : -8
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
                            anchors.margins: 8
                            contentHeight: seasonMenuCol.implicitHeight
                            clip: true

                            ColumnLayout {
                                id: seasonMenuCol
                                width: parent.width
                                spacing: 2

                                Repeater {
                                    id: seasonRep
                                    model: appController.selectedShowSeasons
                                    delegate: Rectangle {
                                        id: seasonRow
                                        required property int index
                                        required property var modelData
                                        readonly property bool isCurrent: modelData === appController.episodesModel.activeSeason

                                        Layout.fillWidth: true
                                        implicitHeight: 34
                                        radius: 6
                                        color: isCurrent
                                               ? theme.surfaceActiveRow
                                               : (seasonRowHover.containsMouse ? "#28282D" : "transparent")
                                        border.color: seasonRow.activeFocus ? "#FFFFFF" : "transparent"
                                        border.width: seasonRow.activeFocus ? 2 : 0
                                        activeFocusOnTab: root.seasonMenuOpen

                                        function chooseSeason() {
                                            appController.episodesModel.activeSeason = seasonRow.modelData;
                                            root.seasonMenuOpen = false;
                                            seasonTrigger.forceActiveFocus();
                                        }

                                        Keys.onUpPressed: {
                                            if (seasonRow.index > 0) seasonRep.itemAt(seasonRow.index - 1).forceActiveFocus();
                                            else seasonTrigger.forceActiveFocus();
                                        }
                                        Keys.onDownPressed: {
                                            if (seasonRow.index + 1 < seasonRep.count) seasonRep.itemAt(seasonRow.index + 1).forceActiveFocus();
                                        }
                                        Keys.onReturnPressed: chooseSeason()
                                        Keys.onEnterPressed: chooseSeason()
                                        Keys.onSpacePressed: chooseSeason()
                                        Keys.onEscapePressed: function(event) {
                                            event.accepted = true;
                                            root.seasonMenuOpen = false;
                                            seasonTrigger.forceActiveFocus();
                                        }

                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.leftMargin: 12
                                            anchors.rightMargin: 12

                                            Text {
                                                Layout.fillWidth: true
                                                text: "Season " + modelData
                                                textFormat: Text.PlainText
                                                color: isCurrent ? theme.textPrimary : theme.textSecondary
                                                font.family: theme.fontFamilyBody
                                                font.pixelSize: theme.sp(15)
                                                font.weight: isCurrent ? Font.DemiBold : Font.Normal
                                            }

                                            Rectangle {
                                                visible: isCurrent
                                                width: 6
                                                height: 6
                                                radius: 3
                                                color: theme.textPrimary
                                            }
                                        }

                                        MouseArea {
                                            id: seasonRowHover
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: seasonRow.chooseSeason()
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
