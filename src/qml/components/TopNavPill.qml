import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root
    required property var theme
    property string activeTab: "movies"
    property bool searchExpanded: false
    property string searchText: ""
    property bool refreshing: false

    signal tabSelected(string tabId)
    signal searchTextEdited(string text)
    signal refreshRequested()
    signal moveFocusDownRequested()

    readonly property bool compact: parent ? parent.width < 640 : false
    readonly property int maxPillWidth: parent ? Math.max(240, parent.width - 32) : 700
    implicitHeight: Math.max(36, theme.sp(42))
    implicitWidth: Math.min(maxPillWidth, navLayout.implicitWidth + 16)
    radius: implicitHeight / 2
    color: theme.navPillBg
    border.color: "#40FFFFFF"
    border.width: 1
    clip: true

    Behavior on implicitWidth {
        NumberAnimation {
            duration: theme.animMedium
            easing.type: Easing.BezierSpline
            easing.bezierCurve: theme.curveEnter
        }
    }

    function focusActiveTabButton() {
        for (var i = 0; i < tabRepeater.count; ++i) {
            var it = tabRepeater.itemAt(i);
            if (it && it.modelData.id === root.activeTab) {
                it.forceActiveFocus();
                return;
            }
        }
        if (tabRepeater.count > 0 && tabRepeater.itemAt(0)) {
            tabRepeater.itemAt(0).forceActiveFocus();
        }
    }

    function focusSearch() {
        root.searchExpanded = true;
        searchInput.forceActiveFocus();
        searchInput.cursorPosition = searchInput.text.length;
    }

    function appendSearchAndFocus(ch) {
        if (!root.searchExpanded) {
            root.searchExpanded = true;
        }
        searchInput.text = searchInput.text + ch;
        searchInput.forceActiveFocus();
        searchInput.cursorPosition = searchInput.text.length;
    }

    function clearAndCloseSearch() {
        var hadFocus = searchInput.activeFocus;
        searchInput.text = "";
        root.searchExpanded = false;
        if (hadFocus) {
            root.moveFocusDownRequested();
        }
    }

    RowLayout {
        id: navLayout
        anchors.centerIn: parent
        spacing: root.compact ? 2 : 4

        Repeater {
            id: tabRepeater
            model: [
                { id: "home", label: "Home" },
                { id: "movies", label: "Movies" },
                { id: "shows", label: "Shows" },
                { id: "settings", label: "Settings" }
            ]

            delegate: Rectangle {
                id: tabBtn
                required property int index
                required property var modelData
                readonly property bool isActive: root.activeTab === modelData.id

                readonly property int tabPad: root.compact ? Math.max(8, Math.round(12 / Math.max(1.0, theme.uiScale))) : theme.sp(26)
                implicitWidth: Math.max(root.compact ? 44 : theme.sp(68), tabLabel.implicitWidth + tabPad)
                implicitHeight: Math.max(28, theme.sp(32))
                radius: implicitHeight / 2
                color: isActive ? theme.navActivePill : (tabHover.containsMouse ? "#28000000" : "transparent")
                border.color: tabBtn.activeFocus ? "#FF000000" : "transparent"
                border.width: tabBtn.activeFocus && !isActive ? 2 : 0
                scale: tabHover.pressed ? 0.96 : 1.0
                activeFocusOnTab: true

                Rectangle {
                    visible: tabBtn.activeFocus && tabBtn.isActive
                    anchors.fill: parent
                    anchors.margins: -2
                    radius: parent.radius + 2
                    color: "transparent"
                    border.color: "#FFFFFF"
                    border.width: 2
                }

                Keys.onLeftPressed: {
                    if (tabBtn.index > 0) tabRepeater.itemAt(tabBtn.index - 1).forceActiveFocus();
                }
                Keys.onRightPressed: {
                    if (tabBtn.index + 1 < tabRepeater.count) {
                        tabRepeater.itemAt(tabBtn.index + 1).forceActiveFocus();
                    } else if (root.searchExpanded) {
                        searchInput.forceActiveFocus();
                    } else {
                        searchBtn.forceActiveFocus();
                    }
                }
                Keys.onDownPressed: root.moveFocusDownRequested()
                Keys.onReturnPressed: root.tabSelected(tabBtn.modelData.id)
                Keys.onEnterPressed: root.tabSelected(tabBtn.modelData.id)
                Keys.onSpacePressed: root.tabSelected(tabBtn.modelData.id)

                Behavior on color { ColorAnimation { duration: theme.animFast } }
                Behavior on scale {
                    NumberAnimation {
                        duration: theme.animFast
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: theme.curveMicro
                    }
                }

                Text {
                    id: tabLabel
                    anchors.centerIn: parent
                    text: modelData.label
                    textFormat: Text.PlainText
                    color: isActive ? theme.navActiveText : theme.navInactiveText
                    font.family: theme.fontFamilyHeading
                    font.pixelSize: root.compact ? 13 : theme.sp(14)
                    font.weight: Font.Bold
                }

                MouseArea {
                    id: tabHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.tabSelected(tabBtn.modelData.id)
                }
            }
        }

        Rectangle {
            id: searchBox
            visible: width > 1 || root.searchExpanded
            implicitWidth: root.searchExpanded
                           ? (root.compact ? Math.max(68, Math.min(112, root.maxPillWidth - 290)) : theme.sp(174))
                           : 0
            implicitHeight: Math.max(26, theme.sp(30))
            radius: implicitHeight / 2
            color: "#CC030303"
            border.color: searchInput.activeFocus ? "#FFFFFF" : "#40FFFFFF"
            border.width: searchInput.activeFocus ? 2 : 1
            opacity: root.searchExpanded ? 1.0 : 0.0
            clip: true

            Behavior on implicitWidth {
                NumberAnimation {
                    duration: theme.animMedium
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveEnter
                }
            }
            Behavior on opacity {
                NumberAnimation {
                    duration: theme.animFast
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveStandard
                }
            }

            TextInput {
                id: searchInput
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 28
                verticalAlignment: TextInput.AlignVCenter
                color: "#FFFFFF"
                selectionColor: "#4DFFFFFF"
                font.family: theme.fontFamilyBody
                font.pixelSize: theme.sp(13)
                clip: true
                activeFocusOnTab: root.searchExpanded
                text: ""
                onTextChanged: {
                    if (root.searchText !== text) root.searchText = text;
                    root.searchTextEdited(text);
                }
                Keys.onDownPressed: root.moveFocusDownRequested()
                Keys.onReturnPressed: root.moveFocusDownRequested()
                Keys.onEnterPressed: root.moveFocusDownRequested()
                Keys.onEscapePressed: function(event) {
                    event.accepted = true;
                    root.clearAndCloseSearch();
                    root.moveFocusDownRequested();
                }

                Text {
                    anchors.fill: parent
                    verticalAlignment: Text.AlignVCenter
                    text: "Filter library..."
                    color: "#9E9EA8"
                    font.family: theme.fontFamilyBody
                    font.pixelSize: theme.sp(13)
                    visible: !searchInput.text
                }
            }

            MaterialIcon {
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                icon: "close"
                size: 15
                color: "#D4D4DC"

                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -4
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.clearAndCloseSearch()
                }
            }
        }

        Rectangle {
            id: searchBtn
            implicitWidth: Math.max(28, theme.sp(32))
            implicitHeight: implicitWidth
            radius: implicitWidth / 2
            color: searchBtnHover.containsMouse ? "#28000000" : "transparent"
            border.color: searchBtn.activeFocus ? "#FF000000" : "transparent"
            border.width: searchBtn.activeFocus ? 2 : 0
            scale: searchBtnHover.pressed ? 0.92 : 1.0
            activeFocusOnTab: true

            Keys.onLeftPressed: {
                if (root.searchExpanded) searchInput.forceActiveFocus();
                else if (tabRepeater.count > 0) tabRepeater.itemAt(tabRepeater.count - 1).forceActiveFocus();
            }
            Keys.onRightPressed: refreshBtn.forceActiveFocus()
            Keys.onDownPressed: root.moveFocusDownRequested()
            Keys.onReturnPressed: searchBtnHover.toggleSearch()
            Keys.onEnterPressed: searchBtnHover.toggleSearch()
            Keys.onSpacePressed: searchBtnHover.toggleSearch()

            Behavior on color { ColorAnimation { duration: theme.animFast } }
            Behavior on scale {
                NumberAnimation {
                    duration: theme.animFast
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveMicro
                }
            }

            MaterialIcon {
                anchors.centerIn: parent
                icon: "search"
                size: 19
                color: "#030303"
            }

            MouseArea {
                id: searchBtnHover
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                function toggleSearch() {
                    if (!root.searchExpanded) {
                        root.searchExpanded = true;
                        searchInput.forceActiveFocus();
                    } else {
                        root.clearAndCloseSearch();
                    }
                }
                onClicked: toggleSearch()
            }
        }

        Rectangle {
            id: refreshBtn
            implicitWidth: Math.max(28, theme.sp(32))
            implicitHeight: implicitWidth
            radius: implicitWidth / 2
            color: syncBtnHover.containsMouse ? "#28000000" : "transparent"
            border.color: refreshBtn.activeFocus ? "#FF000000" : "transparent"
            border.width: refreshBtn.activeFocus ? 2 : 0
            scale: syncBtnHover.pressed ? 0.92 : 1.0
            activeFocusOnTab: true

            Keys.onLeftPressed: searchBtn.forceActiveFocus()
            Keys.onDownPressed: root.moveFocusDownRequested()
            Keys.onReturnPressed: if (!root.refreshing) root.refreshRequested()
            Keys.onEnterPressed: if (!root.refreshing) root.refreshRequested()
            Keys.onSpacePressed: if (!root.refreshing) root.refreshRequested()

            Behavior on color { ColorAnimation { duration: theme.animFast } }
            Behavior on scale {
                NumberAnimation {
                    duration: theme.animFast
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: theme.curveMicro
                }
            }

            MaterialIcon {
                anchors.centerIn: parent
                icon: "refresh"
                size: 19
                color: "#030303"
                RotationAnimation on rotation {
                    running: root.refreshing
                    from: 0
                    to: 360
                    duration: 850
                    loops: Animation.Infinite
                }
            }

            MouseArea {
                id: syncBtnHover
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: root.refreshing ? Qt.ArrowCursor : Qt.PointingHandCursor
                onClicked: if (!root.refreshing) root.refreshRequested()
            }
        }
    }
}
