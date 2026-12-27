import QtQuick
import QtQuick.Layouts
import "../../components"

ColumnLayout {
    id: root
    required property var theme
    required property var config
    required property var appController
    property var themeManager: null
    property var ensureVisibleFn: null

    function ensureVis(item) {
        if (ensureVisibleFn) ensureVisibleFn(item);
    }

    spacing: 16

    // 1. Interface Scale Card
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: scaleCol.implicitHeight + 36
        radius: theme.radiusDialog
        color: theme.surfaceDialog
        border.color: theme.surfaceDialogBorder
        border.width: 1

        ColumnLayout {
            id: scaleCol
            anchors.fill: parent
            anchors.margins: 18
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                MaterialIcon {
                    icon: "display_settings"
                    size: 20
                    scaleFactor: theme.uiScale
                    color: theme.textPrimary
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        text: "Interface Size"
                        textFormat: Text.PlainText
                        color: theme.textPrimary
                        font.family: theme.fontFamilyBody
                        font.pixelSize: theme.sp(14)
                        font.bold: true
                    }
                    Text {
                        text: "Shortcut: Ctrl + Mouse Wheel or Ctrl + '+' / '-'"
                        textFormat: Text.PlainText
                        color: theme.textMuted
                        font.family: theme.fontFamilyBody
                        font.pixelSize: 11
                    }
                }

                Text {
                    text: Math.round(config.uiScale * 100) + "%"
                    textFormat: Text.PlainText
                    color: theme.textSecondary
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(13)
                    font.weight: Font.DemiBold
                }

                Rectangle {
                    id: resetScaleBtn
                    visible: Math.abs(config.uiScale - 1.0) > 0.01
                    implicitWidth: resetScaleLbl.implicitWidth + 16
                    height: 26
                    radius: 13
                    color: resetScaleHover.containsMouse ? theme.surfaceActiveRow : theme.surfaceElevated
                    border.color: activeFocus ? "#FFFFFF" : theme.surfaceBorder
                    border.width: activeFocus ? 2 : 1
                    activeFocusOnTab: visible
                    onActiveFocusChanged: if (activeFocus) root.ensureVis(resetScaleBtn)
                    Keys.onReturnPressed: config.uiScale = 1.0
                    Text {
                        id: resetScaleLbl
                        anchors.centerIn: parent
                        text: "Reset"
                        textFormat: Text.PlainText
                        color: theme.textSecondary
                        font.pixelSize: 11
                    }
                    MouseArea {
                        id: resetScaleHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: config.uiScale = 1.0
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Repeater {
                    id: scalePresetRep
                    model: [
                        { label: "Compact (85%)", val: 0.85 },
                        { label: "Default (100%)", val: 1.0 },
                        { label: "Comfortable (115%)", val: 1.15 },
                        { label: "Large (130%)", val: 1.30 }
                    ]
                    delegate: Rectangle {
                        id: scalePresetBtn
                        required property int index
                        required property var modelData
                        readonly property bool active: Math.abs(config.uiScale - modelData.val) < 0.02
                        Layout.fillWidth: true
                        height: 32
                        radius: theme.radiusOption
                        color: active ? theme.primaryCtaBg : theme.surfaceElevated
                        border.color: scalePresetBtn.activeFocus ? "#FFFFFF" : (active ? theme.primaryCtaBg : theme.surfaceBorder)
                        border.width: scalePresetBtn.activeFocus ? 2 : 1
                        activeFocusOnTab: true
                        onActiveFocusChanged: if (activeFocus) root.ensureVis(scalePresetBtn)
                        Keys.onLeftPressed: if (scalePresetBtn.index > 0) scalePresetRep.itemAt(scalePresetBtn.index - 1).forceActiveFocus()
                        Keys.onRightPressed: if (scalePresetBtn.index + 1 < scalePresetRep.count) scalePresetRep.itemAt(scalePresetBtn.index + 1).forceActiveFocus()
                        Keys.onReturnPressed: config.uiScale = scalePresetBtn.modelData.val
                        Text {
                            anchors.fill: parent
                            anchors.leftMargin: 4; anchors.rightMargin: 4
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            text: modelData.label
                            textFormat: Text.PlainText
                            color: active ? theme.primaryCtaFg : theme.textSecondary
                            font.family: theme.fontFamilyBody
                            font.pixelSize: 11
                            font.weight: active ? Font.DemiBold : Font.Normal
                            elide: Text.ElideRight
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: config.uiScale = scalePresetBtn.modelData.val
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Text { text: "75%"; textFormat: Text.PlainText; color: theme.textMuted; font.pixelSize: 11 }

                Item {
                    id: uiScaleSlider
                    Layout.fillWidth: true
                    height: 22
                    activeFocusOnTab: true
                    onActiveFocusChanged: if (activeFocus) root.ensureVis(uiScaleSlider)
                    Keys.onLeftPressed: appController.adjustUiScale(-0.05)
                    Keys.onRightPressed: appController.adjustUiScale(0.05)

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width; height: 5; radius: 2.5
                        color: theme.surfaceElevated
                        Rectangle {
                            height: parent.height
                            width: parent.width * Math.max(0.0, Math.min(1.0, (config.uiScale - 0.75) / 0.75))
                            radius: 2.5
                            color: theme.accent
                        }
                    }

                    Rectangle {
                        width: 14; height: 14; radius: 7
                        anchors.verticalCenter: parent.verticalCenter
                        x: Math.max(0, Math.min(parent.width - width,
                            parent.width * ((config.uiScale - 0.75) / 0.75) - width / 2))
                        color: theme.primaryCtaBg
                    }

                    MouseArea {
                        anchors.fill: parent
                        preventStealing: true
                        cursorShape: Qt.PointingHandCursor
                        onPressed: function(m) {
                            var raw = 0.75 + (m.x / Math.max(1, width)) * 0.75;
                            config.uiScale = Math.round(Math.max(0.75, Math.min(1.50, raw)) * 20) / 20.0;
                        }
                        onPositionChanged: function(m) {
                            if (pressed) {
                                var raw = 0.75 + (m.x / Math.max(1, width)) * 0.75;
                                config.uiScale = Math.round(Math.max(0.75, Math.min(1.50, raw)) * 20) / 20.0;
                            }
                        }
                    }
                }

                Text { text: "150%"; textFormat: Text.PlainText; color: theme.textMuted; font.pixelSize: 11 }
            }
        }
    }

    // 2. Match Banner Colors Card
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: bannerMatchRow.implicitHeight + 36
        radius: theme.radiusDialog
        color: theme.surfaceDialog
        border.color: theme.surfaceDialogBorder
        border.width: 1

        RowLayout {
            id: bannerMatchRow
            anchors.fill: parent
            anchors.margins: 18
            spacing: 16

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                Text {
                    Layout.fillWidth: true
                    text: "Match banner colors"
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(14)
                    font.bold: true
                }

                Text {
                    Layout.fillWidth: true
                    text: "Extract the active selection and focus border color from the current hero banner on Home, Movies, and Shows."
                    textFormat: Text.PlainText
                    color: theme.textMuted
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(12)
                    wrapMode: Text.WordWrap
                }
            }

            Rectangle {
                id: dynamicBannerSwitch
                objectName: "dynamicBannerColorsToggle"
                implicitWidth: 46
                implicitHeight: 26
                radius: 13
                color: config.dynamicBannerColors ? theme.primaryCtaBg : theme.surfaceElevated
                border.color: activeFocus ? theme.selectionRing : (config.dynamicBannerColors ? theme.primaryCtaBg : theme.surfaceBorderStrong)
                border.width: activeFocus ? 2 : 1
                activeFocusOnTab: true
                onActiveFocusChanged: if (activeFocus) root.ensureVis(dynamicBannerSwitch)

                function toggle() {
                    config.dynamicBannerColors = !config.dynamicBannerColors;
                }

                Keys.onReturnPressed: toggle()
                Keys.onEnterPressed: toggle()
                Keys.onSpacePressed: toggle()

                Behavior on color { ColorAnimation { duration: theme.animFast } }

                Rectangle {
                    width: 18
                    height: 18
                    radius: 9
                    anchors.verticalCenter: parent.verticalCenter
                    x: config.dynamicBannerColors ? parent.width - width - 4 : 4
                    color: config.dynamicBannerColors ? theme.primaryCtaFg : theme.textMuted
                    Behavior on x {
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
                    onClicked: dynamicBannerSwitch.toggle()
                }
            }
        }
    }

    // 3. Themes Card
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: themesCol.implicitHeight + 36
        radius: theme.radiusDialog
        color: theme.surfaceDialog
        border.color: theme.surfaceDialogBorder
        border.width: 1

        ColumnLayout {
            id: themesCol
            anchors.fill: parent
            anchors.margins: 18
            spacing: 12

            Text {
                text: "Themes"
                textFormat: Text.PlainText
                color: theme.textPrimary
                font.family: theme.fontFamilyBody
                font.pixelSize: theme.sp(14)
                font.bold: true
            }

            Flow {
                Layout.fillWidth: true
                spacing: 10

                Repeater {
                    model: themeManager ? themeManager.availableThemes : []
                    delegate: Rectangle {
                        id: themeCard
                        required property var modelData
                        readonly property bool selected: themeManager && themeManager.activeThemeId === modelData.id
                        width: Math.max(200, theme.sp(228))
                        implicitHeight: thCol.implicitHeight + 22
                        radius: theme.radiusOption
                        color: selected ? theme.surfaceActiveRow : theme.surfaceElevated
                        border.color: themeCard.activeFocus ? "#FFFFFF" : (selected ? theme.accent : theme.surfaceBorder)
                        border.width: themeCard.activeFocus || selected ? 2 : 1
                        activeFocusOnTab: true
                        onActiveFocusChanged: if (activeFocus) root.ensureVis(themeCard)
                        Keys.onReturnPressed: if (themeManager) themeManager.selectTheme(themeCard.modelData.id)

                        ColumnLayout {
                            id: thCol
                            anchors.fill: parent
                            anchors.margins: 11
                            spacing: 6

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Row {
                                    spacing: 3
                                    Rectangle { width: 11; height: 11; radius: 5.5; color: modelData.previewBg; border.color: "#44FFFFFF"; border.width: 1 }
                                    Rectangle { width: 11; height: 11; radius: 5.5; color: modelData.previewSurface; border.color: "#44FFFFFF"; border.width: 1 }
                                    Rectangle { width: 11; height: 11; radius: 5.5; color: modelData.previewAccent }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.name
                                    textFormat: Text.PlainText
                                    color: theme.textPrimary
                                    font.family: theme.fontFamilyBody
                                    font.pixelSize: theme.sp(13)
                                    font.bold: true
                                    elide: Text.ElideRight
                                }
                                Rectangle {
                                    visible: Boolean(modelData.hasCustomOsd)
                                    implicitWidth: osdBadgeLbl.implicitWidth + 10
                                    height: 18
                                    radius: 9
                                    color: theme.surfaceMenu
                                    border.color: theme.surfaceBorder
                                    border.width: 1
                                    Text {
                                        id: osdBadgeLbl
                                        anchors.centerIn: parent
                                        text: "OSD"
                                        textFormat: Text.PlainText
                                        color: theme.textSecondary
                                        font.pixelSize: 10
                                    }
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                text: modelData.description || ("By " + modelData.author)
                                textFormat: Text.PlainText
                                color: theme.textMuted
                                font.family: theme.fontFamilyBody
                                font.pixelSize: 11
                                wrapMode: Text.WordWrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (themeManager) themeManager.selectTheme(themeCard.modelData.id)
                        }
                    }
                }
            }
        }
    }
}
