import QtQuick
import QtQuick.Layouts

Item {
    id: root
    required property var theme
    property bool keyringWarningVisible: false
    property string keyringWarningText: ""
    property bool transientVisible: false
    property string transientText: ""
    property string transientLevel: "info"
    signal dismissTransient()
    signal dismissKeyringWarning()

    implicitHeight: stack.implicitHeight
    visible: keyringBanner.visible || transientBanner.visible

    component BannerCard: Rectangle {
        id: card
        property bool shown: false
        property string messageText: ""
        property string iconName: "info"
        property color iconColor: root.theme.accent
        property color hoverTint: "#22FFFFFF"
        signal dismissClicked()

        opacity: shown ? 1.0 : 0.0
        visible: opacity > 0.01
        Layout.fillWidth: true
        implicitHeight: row.implicitHeight + 24
        radius: 14
        border.width: 1

        transform: Translate {
            y: card.shown ? 0 : -14
            Behavior on y {
                NumberAnimation {
                    duration: root.theme.animMedium
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: root.theme.curveEnter
                }
            }
        }
        Behavior on opacity {
            NumberAnimation {
                duration: root.theme.animMedium
                easing.type: Easing.BezierSpline
                easing.bezierCurve: root.theme.curveStandard
            }
        }

        RowLayout {
            id: row
            anchors.fill: parent
            anchors.margins: 12
            spacing: 10

            MaterialIcon {
                icon: card.iconName
                size: 18
                color: card.iconColor
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                Layout.fillWidth: true
                text: card.messageText
                textFormat: Text.PlainText
                color: root.theme.textPrimary
                font.family: root.theme.fontFamilyBody
                font.pixelSize: root.theme.sp(13)
                wrapMode: Text.WordWrap
            }

            Rectangle {
                width: 26
                height: 26
                radius: 13
                color: dismissMouse.containsMouse ? card.hoverTint : "transparent"
                MaterialIcon {
                    anchors.centerIn: parent
                    icon: "close"
                    size: 16
                    color: root.theme.textSecondary
                }
                MouseArea {
                    id: dismissMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: card.dismissClicked()
                }
            }
        }
    }

    ColumnLayout {
        id: stack
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(parent.width - 48, theme.sp(680))
        spacing: 8

        BannerCard {
            id: keyringBanner
            shown: root.keyringWarningVisible && root.keyringWarningText.length > 0
            messageText: root.keyringWarningText
            iconName: "warning"
            iconColor: "#F5B942"
            hoverTint: "#33FFFFFF"
            color: theme.warningBg
            border.color: theme.warningBorder
            onDismissClicked: root.dismissKeyringWarning()
        }

        BannerCard {
            id: transientBanner
            shown: root.transientVisible && root.transientText.length > 0
            messageText: root.transientText
            iconName: root.transientLevel === "error" ? "error" : "info"
            iconColor: root.transientLevel === "error" ? "#F06A78" : theme.accent
            hoverTint: "#22FFFFFF"
            color: root.transientLevel === "error" ? theme.dangerBg : theme.surfaceDialog
            border.color: root.transientLevel === "error" ? theme.dangerBorder : theme.surfaceDialogBorder
            onDismissClicked: root.dismissTransient()
        }
    }
}
