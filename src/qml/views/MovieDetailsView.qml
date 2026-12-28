import QtQuick
import QtQuick.Effects
import QtQuick.Layouts
import "../components"

Item {
    id: root
    required property var theme
    required property var appController
    property bool macTitlebarOverlay: false
    property string movieGroupKey: ""
    readonly property real backdropHeight: Math.max(
        460, Math.min(Math.round(root.width * 9 / 16), Math.max(root.height * 0.72, 540), 680))

    signal backRequested()
    signal openMovie(string groupKey)
    signal selectVersionRequested(string title, string year, var versions)

    onMovieGroupKeyChanged: scroller.contentY = 0

    readonly property var movieData: {
        if (!movieGroupKey || movieGroupKey.length === 0) return null;
        var m = appController.movieByKey(movieGroupKey);
        if (!m || !m.title) return null;
        return {
            groupKey: m.groupKey || "",
            title: m.title || "",
            year: m.year || "",
            posterUrl: m.posterUrl || "",
            backdropUrl: m.backdropUrl || "",
            overview: m.overview || "",
            versionCount: m.versionCount || 1,
            sizeFormatted: m.sizeFormatted || "",
            accountId: m.primaryAccountId || 0,
            torrentId: m.primaryTorrentId || 0,
            fileId: m.primaryFileId || 0
        };
    }

    function focusPrimary() {
        scroller.contentY = 0;
        playBtn.forceActiveFocus();
    }

    function triggerPlay() {
        if (!root.movieData) return;
        var versions = appController.movieVersionsForKey(root.movieGroupKey);
        if (versions.length > 1) {
            root.selectVersionRequested(
                root.movieData.title, root.movieData.year, versions);
        } else {
            appController.playMovieVersion(
                root.movieData.accountId,
                root.movieData.torrentId,
                root.movieData.fileId,
                root.movieData.title,
                root.movieData.year);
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
        contentHeight: contentCol.implicitHeight + 48
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        ColumnLayout {
            id: contentCol
            width: scroller.width
            spacing: 24

            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: root.backdropHeight

                Image {
                    id: backdropRaw
                    anchors.fill: parent
                    source: root.movieData ? appController.thumbnailSource(root.movieData.backdropUrl || root.movieData.posterUrl) : ""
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

                    Keys.onDownPressed: playBtn.forceActiveFocus()
                    Keys.onRightPressed: playBtn.forceActiveFocus()
                    Keys.onReturnPressed: root.backRequested()
                    Keys.onEnterPressed: root.backRequested()
                    Keys.onSpacePressed: root.backRequested()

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
                            text: "Back"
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
                        onClicked: root.backRequested()
                    }
                }

                RowLayout {
                    anchors.centerIn: parent
                    anchors.verticalCenterOffset: 8
                    width: Math.min(parent.width - (root.width < 720 ? 40 : 96), theme.sp(860))
                    spacing: root.width < 720 ? 22 : theme.sp(64)

                    Rectangle {
                        Layout.preferredWidth: root.width < 760 ? theme.sp(168) : theme.sp(258)
                        Layout.preferredHeight: root.width < 760 ? theme.sp(252) : theme.sp(387)
                        radius: 22
                        color: theme.surfaceElevated

                        RoundedImage {
                            anchors.fill: parent
                            radius: 22
                            source: root.movieData
                                    ? appController.thumbnailSource(root.movieData.posterUrl, 22, 258, 387)
                                    : ""
                        }

                        Text {
                            anchors.centerIn: parent
                            width: parent.width - 32
                            visible: root.movieData && !root.movieData.posterUrl
                            text: root.movieData ? root.movieData.title : ""
                            textFormat: Text.PlainText
                            color: theme.textPrimary
                            font.family: theme.fontFamilyHeading
                            font.pixelSize: theme.sp(22)
                            font.bold: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 14

                        Text {
                            Layout.fillWidth: true
                            text: root.movieData ? root.movieData.title : ""
                            textFormat: Text.PlainText
                            color: theme.textPrimary
                            font.family: theme.fontFamilyHeading
                            font.pixelSize: theme.sp(38)
                            font.bold: true
                            wrapMode: Text.WordWrap
                            maximumLineCount: 2
                        }

                        Text {
                            objectName: "movieMetaText"
                            visible: text.length > 0
                            text: root.movieData ? root.movieData.year : ""
                            textFormat: Text.PlainText
                            color: theme.textSecondary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(20)
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.maximumWidth: theme.sp(420)
                            text: root.movieData ? root.movieData.overview : ""
                            textFormat: Text.PlainText
                            color: theme.textPrimary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: theme.sp(16)
                            lineHeight: 1.35
                            wrapMode: Text.WordWrap
                            maximumLineCount: 6
                            elide: Text.ElideRight
                        }

                        RowLayout {
                            spacing: 16
                            Layout.topMargin: 8

                            Rectangle {
                                id: playBtn
                                implicitWidth: playCtaRow.implicitWidth + 36
                                implicitHeight: Math.max(40, theme.sp(44))
                                radius: implicitHeight / 2
                                color: playHover.containsMouse ? "#E8E8EE" : theme.primaryCtaBg
                                scale: playHover.pressed ? 0.96 : (playBtn.activeFocus ? 1.03 : 1.0)
                                activeFocusOnTab: true

                                Rectangle {
                                    visible: playBtn.activeFocus
                                    anchors.fill: parent
                                    anchors.margins: -3
                                    radius: parent.radius + 3
                                    color: "transparent"
                                    border.color: "#FFFFFF"
                                    border.width: 2
                                }

                                Keys.onUpPressed: backPill.forceActiveFocus()
                                Keys.onLeftPressed: backPill.forceActiveFocus()
                                Keys.onDownPressed: {
                                    if (moreList.count > 0) {
                                        if (moreList.currentIndex < 0) moreList.currentIndex = 0;
                                        moreList.forceActiveFocus();
                                        scroller.contentY = Math.max(0, scroller.contentHeight - scroller.height);
                                    }
                                }
                                Keys.onReturnPressed: root.triggerPlay()
                                Keys.onEnterPressed: root.triggerPlay()
                                Keys.onSpacePressed: root.triggerPlay()

                                Behavior on color { ColorAnimation { duration: theme.animFast } }
                                Behavior on scale {
                                    NumberAnimation {
                                        duration: theme.animFast
                                        easing.type: Easing.BezierSpline
                                        easing.bezierCurve: theme.curveMicro
                                    }
                                }

                                RowLayout {
                                    id: playCtaRow
                                    anchors.centerIn: parent
                                    spacing: 8
                                    MaterialIcon {
                                        icon: "play_arrow"
                                        size: 20
                                        scaleFactor: theme.uiScale
                                        color: theme.primaryCtaFg
                                    }
                                    Text {
                                        text: root.movieData && root.movieData.versionCount > 1
                                              ? "Play (" + root.movieData.versionCount + ")"
                                              : "Play"
                                        textFormat: Text.PlainText
                                        color: theme.primaryCtaFg
                                        font.family: theme.fontFamilyBody
                                        font.pixelSize: theme.sp(17)
                                        font.weight: Font.Medium
                                    }
                                }

                                MouseArea {
                                    id: playHover
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.triggerPlay()
                                }
                            }

                            Rectangle {
                                visible: Boolean(root.movieData && root.movieData.versionCount === 1 && root.movieData.sizeFormatted.length > 0)
                                implicitWidth: movieFileSizeText.implicitWidth + 24
                                implicitHeight: Math.max(32, theme.sp(34))
                                radius: implicitHeight / 2
                                color: "#1AFFFFFF"
                                border.color: "#40FFFFFF"
                                border.width: 1

                                Text {
                                    id: movieFileSizeText
                                    objectName: "movieFileSizeText"
                                    anchors.centerIn: parent
                                    text: root.movieData ? root.movieData.sizeFormatted : ""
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
            }

            ColumnLayout {
                id: moreSection
                readonly property int cardW: Math.round(178 * theme.uiScale)
                readonly property int cardH: Math.round(267 * theme.uiScale)
                readonly property int cardHoverPad: Math.max(8, Math.ceil(cardH * 0.025))
                readonly property var filteredMoreMovies: {
                    var list = appController.homeMovies || [];
                    var out = [];
                    for (var i = 0; i < list.length; ++i) {
                        if (list[i].groupKey !== root.movieGroupKey) out.push(list[i]);
                    }
                    return out;
                }
                visible: filteredMoreMovies.length > 0
                Layout.fillWidth: true
                Layout.leftMargin: theme.sp(39)
                Layout.rightMargin: theme.sp(39)
                spacing: 16

                Text {
                    text: "More in library"
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyHeading
                    font.pixelSize: theme.sp(20)
                    font.weight: Font.DemiBold
                }

                Item {
                    Layout.fillWidth: true
                    Layout.topMargin: -parent.cardHoverPad
                    Layout.leftMargin: -parent.cardHoverPad
                    Layout.rightMargin: -parent.cardHoverPad
                    Layout.preferredHeight: parent.cardH + parent.cardHoverPad * 2
                    clip: true

                    ListView {
                        id: moreList
                        anchors.fill: parent
                        anchors.leftMargin: moreSection.cardHoverPad
                        anchors.rightMargin: moreSection.cardHoverPad
                        orientation: ListView.Horizontal
                        spacing: theme.sp(22)
                        cacheBuffer: 420
                        clip: false
                        activeFocusOnTab: count > 0
                        model: moreSection.filteredMoreMovies

                        onActiveFocusChanged: {
                            if (activeFocus) {
                                if (currentIndex < 0 && count > 0) currentIndex = 0;
                                scroller.contentY = Math.max(0, scroller.contentHeight - scroller.height);
                            }
                        }

                        Keys.onLeftPressed: {
                            if (currentIndex > 0) {
                                currentIndex -= 1;
                                moreNav.ensureIndexVisible(currentIndex, moreSection.cardW, theme.sp(22));
                            }
                        }
                        Keys.onRightPressed: {
                            if (currentIndex + 1 < count) {
                                currentIndex += 1;
                                moreNav.ensureIndexVisible(currentIndex, moreSection.cardW, theme.sp(22));
                            }
                        }
                        Keys.onUpPressed: {
                            scroller.contentY = 0;
                            playBtn.forceActiveFocus();
                        }
                        Keys.onReturnPressed: if (currentItem) currentItem.activate()
                        Keys.onEnterPressed: if (currentItem) currentItem.activate()
                        Keys.onSpacePressed: if (currentItem) currentItem.activate()

                        delegate: Item {
                            id: moreDel
                            required property int index
                            required property var modelData

                            width: moreSection.cardW
                            height: moreSection.cardH + moreSection.cardHoverPad * 2

                            function activate() {
                                moreList.currentIndex = index;
                                scroller.contentY = 0;
                                root.openMovie(modelData.groupKey);
                            }

                            PosterCard {
                                anchors.verticalCenter: parent.verticalCenter
                                width: moreSection.cardW
                                height: moreSection.cardH
                                cardWidth: moreSection.cardW
                                cardHeight: moreSection.cardH
                                theme: root.theme
                                keyboardFocused: moreList.activeFocus && moreList.currentIndex === moreDel.index
                                title: moreDel.modelData.title || ""
                                subtitle: moreDel.modelData.year || ""
                                imageUrl: appController.thumbnailSource(moreDel.modelData.posterUrl || "", root.theme.radiusPoster, 178, 267)
                                showProgress: (moreDel.modelData.percent || 0) > 0
                                progressPercent: moreDel.modelData.percent || 0
                                onClicked: moreDel.activate()
                            }
                        }
                    }

                    CarouselNavButtons {
                        id: moreNav
                        anchors.fill: parent
                        anchors.leftMargin: moreSection.cardHoverPad
                        anchors.rightMargin: moreSection.cardHoverPad
                        theme: root.theme
                        targetList: moreList
                        outerFlickable: scroller
                        allowVerticalWheelFallback: true
                    }
                }
            }
        }
    }
}
