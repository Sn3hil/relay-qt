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

    ColumnLayout {
        id: stack
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(parent.width - 48, theme.sp(680))
        spacing: 8

        Rectangle {
            id: keyringBanner
            readonly property bool shown: root.keyringWarningVisible && root.keyringWarningText.length > 0
            opacity: shown ? 1.0 : 0.0
            visible: opacity > 0.01
            Layout.fillWidth: true
            implicitHeight: keyringRow.implicitHeight + 18
            radius: 14
            color: theme.warningBg
            border.color: theme.warningBorder
            border.width: 1

            transform: Translate {
                y: keyringBanner.shown ? 0 : -14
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

            RowLayout {
                id: keyringRow
                anchors.fill: parent
                anchors.margins: 12
                spacing: 10

                MaterialIcon {
                    icon: "warning"
                    size: 18
                    color: "#F5B942"
                    Layout.alignment: Qt.AlignVCenter
                }

                Text {
                    Layout.fillWidth: true
                    text: root.keyringWarningText
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(13)
                    wrapMode: Text.WordWrap
                }

                Rectangle {
                    width: 26
                    height: 26
                    radius: 13
                    color: dismissKrMouse.containsMouse ? "#33FFFFFF" : "transparent"
                    MaterialIcon {
                        anchors.centerIn: parent
                        icon: "close"
                        size: 16
                        color: theme.textSecondary
                    }
                    MouseArea {
                        id: dismissKrMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.dismissKeyringWarning()
                    }
                }
            }
        }

        Rectangle {
            id: transientBanner
            readonly property bool shown: root.transientVisible && root.transientText.length > 0
            opacity: shown ? 1.0 : 0.0
            visible: opacity > 0.01
            Layout.fillWidth: true
            implicitHeight: transientRow.implicitHeight + 18
            radius: 14
            color: root.transientLevel === "error" ? theme.dangerBg : theme.surfaceDialog
            border.color: root.transientLevel === "error" ? theme.dangerBorder : theme.surfaceDialogBorder
            border.width: 1

            transform: Translate {
                y: transientBanner.shown ? 0 : -14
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

            RowLayout {
                id: transientRow
                anchors.fill: parent
                anchors.margins: 12
                spacing: 10

                MaterialIcon {
                    icon: root.transientLevel === "error" ? "error" : "info"
                    size: 18
                    color: root.transientLevel === "error" ? "#F06A78" : theme.accent
                    Layout.alignment: Qt.AlignVCenter
                }

                Text {
                    Layout.fillWidth: true
                    text: root.transientText
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(13)
                    wrapMode: Text.WordWrap
                }

                Rectangle {
                    width: 26
                    height: 26
                    radius: 13
                    color: dismissTrMouse.containsMouse ? "#22FFFFFF" : "transparent"
                    MaterialIcon {
                        anchors.centerIn: parent
                        icon: "close"
                        size: 16
                        color: theme.textSecondary
                    }
                    MouseArea {
                        id: dismissTrMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.dismissTransient()
                    }
                }
            }
        }
    }
}
