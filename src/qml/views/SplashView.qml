import QtQuick
import QtQuick.Layouts
import "../components"

Item {
    id: root
    required property var theme
    property bool active: false

    anchors.fill: parent
    opacity: active ? 1.0 : 0.0
    visible: opacity > 0.01
    scale: active ? 1.0 : 1.03

    Behavior on opacity {
        NumberAnimation {
            duration: theme.animMedium
            easing.type: Easing.BezierSpline
            easing.bezierCurve: theme.curveStandard
        }
    }
    Behavior on scale {
        NumberAnimation {
            duration: theme.animSlide
            easing.type: Easing.BezierSpline
            easing.bezierCurve: theme.curveEnter
        }
    }

    Rectangle {
        anchors.fill: parent
        color: theme.bgCanvas

        Rectangle {
            width: Math.min(parent.width * 0.85, theme.sp(680))
            height: theme.sp(420)
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: -160
            radius: 300
            color: "#16FFFFFF"
            opacity: 0.25
        }
    }

    ColumnLayout {
        anchors.centerIn: parent
        spacing: theme.sp(18)

        Text {
            Layout.alignment: Qt.AlignHCenter
            text: "Relay"
            textFormat: Text.PlainText
            color: theme.textPrimary
            font.family: theme.fontFamilyHeading
            font.pixelSize: theme.sp(44)
            font.bold: true
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: theme.sp(10)

            MaterialIcon {
                icon: "progress_activity"
                size: 18
                scaleFactor: theme.uiScale
                color: theme.accent
                RotationAnimation on rotation {
                    running: root.visible
                    from: 0
                    to: 360
                    duration: 900
                    loops: Animation.Infinite
                }
            }

            Text {
                text: "Restoring session..."
                textFormat: Text.PlainText
                color: theme.textMuted
                font.family: theme.fontFamilyBody
                font.pixelSize: theme.sp(14)
            }
        }
    }
}
