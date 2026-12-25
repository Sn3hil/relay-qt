import QtQuick
import QtQuick.Layouts

FocusScope {
    id: root
    required property var theme
    property bool open: false
    property string movieTitle: ""
    property string movieYear: ""
    property var versions: []
    property int selectedIndex: 0

    signal versionChosen(var versionItem)
    signal closed()

    anchors.fill: parent
    opacity: open ? 1.0 : 0.0
    visible: opacity > 0.01
    z: 100

    Behavior on opacity {
        NumberAnimation {
            duration: theme.animMedium
            easing.type: Easing.BezierSpline
            easing.bezierCurve: theme.curveStandard
        }
    }

    onOpenChanged: {
        if (open) {
            selectedIndex = 0;
            versionFlick.contentY = 0;
            forceActiveFocus();
        }
    }

    Keys.onTabPressed: function(event) {
        if (!root.open) return;
        event.accepted = true;
        if (closeBtn.activeFocus) root.forceActiveFocus();
        else closeBtn.forceActiveFocus();
    }
    Keys.onBacktabPressed: function(event) {
        if (!root.open) return;
        event.accepted = true;
        if (closeBtn.activeFocus) root.forceActiveFocus();
        else closeBtn.forceActiveFocus();
    }

    Keys.onPressed: function(event) {
        if (!root.open || !versions || versions.length === 0) return;
        if (event.key === Qt.Key_Up) {
            event.accepted = true;
            selectedIndex = Math.max(0, selectedIndex - 1);
            ensureRowVisible(selectedIndex);
        } else if (event.key === Qt.Key_Down) {
            event.accepted = true;
            selectedIndex = Math.min(versions.length - 1, selectedIndex + 1);
            ensureRowVisible(selectedIndex);
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            event.accepted = true;
            if (selectedIndex >= 0 && selectedIndex < versions.length) {
                root.versionChosen(versions[selectedIndex]);
            }
        }
    }

    Keys.onReleased: function(event) {
        if (event.key === Qt.Key_Escape && !event.isAutoRepeat) {
            event.accepted = true;
            root.closed();
        }
    }

    function ensureRowVisible(idx) {
        var rowY = idx * 88;
        if (rowY < versionFlick.contentY) versionFlick.contentY = rowY;
        else if (rowY + 76 > versionFlick.contentY + versionFlick.height) {
            versionFlick.contentY = rowY + 76 - versionFlick.height;
        }
    }

    Rectangle {
        anchors.fill: parent
        color: theme.modalScrim

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: root.closed()
        }
    }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, theme.sp(624))
        implicitHeight: Math.min(parent.height - 64, dialogCol.implicitHeight + 56)
        radius: theme.radiusDialog
        color: theme.surfaceDialog
        border.color: theme.surfaceDialogBorder
        border.width: 1
        scale: root.open ? 1.0 : 0.96

        Behavior on scale {
            NumberAnimation {
                duration: theme.animSlide
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveEnter
            }
        }

        transform: Translate {
            y: root.open ? 0 : 14
            Behavior on y {
                NumberAnimation {
                    duration: theme.animSlide
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveEnter
                }
            }
        }

        MouseArea { anchors.fill: parent }

        ColumnLayout {
            id: dialogCol
            anchors.fill: parent
            anchors.margins: 28
            spacing: 24

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    Text {
                        text: "Select Version"
                        textFormat: Text.PlainText
                        color: theme.textPrimary
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(24)
                        font.bold: true
                    }

                    Text {
                        text: root.movieTitle.length > 0
                              ? "Choose a version of " + root.movieTitle + " to play."
                              : "Choose a version to play."
                        textFormat: Text.PlainText
                        color: theme.textMuted
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(14)
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                Rectangle {
                    id: closeBtn
                    width: 32
                    height: 32
                    radius: 16
                    color: closeHover.containsMouse ? theme.surfaceElevated : "transparent"
                    border.color: activeFocus ? "#FFFFFF" : "transparent"
                    border.width: activeFocus ? 2 : 0
                    Layout.alignment: Qt.AlignTop
                    activeFocusOnTab: root.open
                    Keys.onReturnPressed: root.closed()
                    Keys.onEnterPressed: root.closed()
                    Keys.onSpacePressed: root.closed()

                    Behavior on color { ColorAnimation { duration: theme.animFast } }

                    MaterialIcon {
                        anchors.centerIn: parent
                        icon: "close"
                        size: 18
                        color: theme.textSecondary
                    }

                    MouseArea {
                        id: closeHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.closed()
                    }
                }
            }

            Flickable {
                id: versionFlick
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(360, versionsCol.implicitHeight)
                contentHeight: versionsCol.implicitHeight
                clip: true

                ColumnLayout {
                    id: versionsCol
                    width: parent.width
                    spacing: 12

                    Repeater {
                        model: root.versions

                        delegate: Rectangle {
                            required property int index
                            required property var modelData
                            readonly property bool highlighted: rowHover.containsMouse || (root.selectedIndex === index)
                            Layout.fillWidth: true
                            implicitHeight: 76
                            radius: theme.radiusOption
                            color: highlighted ? theme.surfaceActiveRow : theme.surfaceElevated
                            border.color: (root.activeFocus && root.selectedIndex === index)
                                          ? "#FFFFFF"
                                          : (highlighted ? theme.surfaceBorderStrong : theme.surfaceBorder)
                            border.width: (root.activeFocus && root.selectedIndex === index) ? 2 : 1

                            Behavior on color { ColorAnimation { duration: theme.animFast } }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 20
                                spacing: 16

                                Rectangle {
                                    width: 44
                                    height: 44
                                    radius: 10
                                    color: "transparent"
                                    border.color: theme.textPrimary
                                    border.width: 2

                                    Text {
                                        anchors.centerIn: parent
                                        text: modelData.qualityBadge || "HD"
                                        textFormat: Text.PlainText
                                        color: theme.textPrimary
                                        font.family: theme.fontFamilyBody
                                        font.pixelSize: 13
                                        font.bold: true
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.label || modelData.filename
                                        textFormat: Text.PlainText
                                        color: theme.textPrimary
                                        font.family: theme.fontFamilyBody
                                        font.pixelSize: theme.sp(17)
                                        font.bold: true
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        visible: modelData.filename && modelData.filename !== modelData.label
                                        text: modelData.filename
                                        textFormat: Text.PlainText
                                        color: theme.textMuted
                                        font.family: theme.fontFamilyBody
                                        font.pixelSize: theme.sp(12)
                                        elide: Text.ElideMiddle
                                    }
                                }

                                Text {
                                    text: modelData.sizeFormatted || ""
                                    textFormat: Text.PlainText
                                    color: theme.textMutedAlt
                                    font.family: theme.fontFamilyBody
                                    font.pixelSize: theme.sp(14)
                                }

                                MaterialIcon {
                                    icon: "play_arrow"
                                    size: 20
                                    color: highlighted ? theme.textPrimary : theme.textMuted
                                }
                            }

                            MouseArea {
                                id: rowHover
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onEntered: root.selectedIndex = index
                                onClicked: root.versionChosen(modelData)
                            }
                        }
                    }
                }
            }
        }
    }
}
