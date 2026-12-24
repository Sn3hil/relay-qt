import QtQuick

Item {
    id: root
    required property var theme
    property string title: ""
    property string subtitle: ""
    property string imageUrl: ""
    property int progressPercent: 0
    property bool showProgress: false
    property string badgeText: ""
    property real cardWidth: 178
    property real cardHeight: 236
    property bool keyboardFocused: false

    signal clicked()

    implicitWidth: cardWidth
    implicitHeight: cardHeight

    readonly property bool isHighlighted: hoverArea.containsMouse || root.keyboardFocused

    Item {
        id: cardContainer
        anchors.fill: parent
        scale: root.isHighlighted ? 1.035 : 1.0
        Behavior on scale {
            NumberAnimation {
                duration: theme.animFast
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveMicro
            }
        }

        // Solid elevated rounded surface (zero FBO layers)
        Rectangle {
            anchors.fill: parent
            radius: theme.radiusPoster
            color: theme.surfaceElevated
        }

        // Title + year fallback shown while thumbnail downloads or when poster is unavailable
        Column {
            anchors.centerIn: parent
            width: parent.width - 24
            spacing: 6
            visible: posterImage.status !== Image.Ready

            Text {
                width: parent.width
                text: root.title
                textFormat: Text.PlainText
                color: theme.textPrimary
                font.family: theme.fontFamilyBody
                font.pixelSize: Math.max(12, Math.round(root.cardWidth * 0.084))
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
            }

            Text {
                width: parent.width
                visible: root.subtitle.length > 0
                text: root.subtitle
                textFormat: Text.PlainText
                color: theme.textMuted
                font.family: theme.fontFamilyBody
                font.pixelSize: Math.max(10, Math.round(root.cardWidth * 0.068))
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
            }
        }

        // Pre-clipped antialiased rounded thumbnail with smooth Apple fade-in
        Image {
            id: posterImage
            anchors.fill: parent
            source: root.imageUrl
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            cache: true
            opacity: status === Image.Ready ? 1.0 : 0.0
            visible: opacity > 0.01
            Behavior on opacity {
                NumberAnimation {
                    duration: theme.animMedium
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveEnter
                }
            }
        }

        // Version / Up Next badge
        Rectangle {
            visible: root.badgeText.length > 0
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: 10
            implicitWidth: badgeLbl.implicitWidth + 14
            implicitHeight: 22
            radius: 11
            color: "#D9030303"
            border.color: "#4DFFFFFF"
            border.width: 1

            Text {
                id: badgeLbl
                anchors.centerIn: parent
                text: root.badgeText
                textFormat: Text.PlainText
                color: "#FFFFFF"
                font.family: theme.fontFamilyBody
                font.pixelSize: 10
                font.bold: true
            }
        }

        // Bottom gradient scrim + hover/focus title + watch progress
        Rectangle {
            opacity: (root.showProgress || root.isHighlighted) ? 1.0 : 0.0
            visible: opacity > 0.01
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 60
            topLeftRadius: 0
            topRightRadius: 0
            bottomLeftRadius: theme.radiusPoster
            bottomRightRadius: theme.radiusPoster
            gradient: Gradient {
                GradientStop { position: 0.0; color: "transparent" }
                GradientStop { position: 1.0; color: "#E6000000" }
            }
            Behavior on opacity {
                NumberAnimation {
                    duration: theme.animFast
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveMicro
                }
            }

            Text {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: progressTrack.visible ? progressTrack.top : parent.bottom
                anchors.margins: 10
                anchors.bottomMargin: progressTrack.visible ? 6 : 10
                text: root.title
                textFormat: Text.PlainText
                color: theme.textPrimary
                font.family: theme.fontFamilyBody
                font.pixelSize: 12
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                visible: root.isHighlighted
            }

            Rectangle {
                id: progressTrack
                visible: root.showProgress && root.progressPercent > 0
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 10
                height: 4
                radius: 2
                color: "#4DFFFFFF"

                Rectangle {
                    height: parent.height
                    width: parent.width * Math.max(0.0, Math.min(1.0, root.progressPercent / 100.0))
                    radius: 2
                    color: theme.accent
                }
            }
        }

        // Outer border + crisp keyboard focus ring
        Rectangle {
            anchors.fill: parent
            radius: theme.radiusPoster
            color: "transparent"
            border.color: root.keyboardFocused ? "#FFFFFF" : (hoverArea.containsMouse ? "#B0FFFFFF" : "#1FFFFFFF")
            border.width: root.keyboardFocused ? 3 : (hoverArea.containsMouse ? 2 : 1)
            Behavior on border.color { ColorAnimation { duration: theme.animFast } }
        }
    }

    MouseArea {
        id: hoverArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
