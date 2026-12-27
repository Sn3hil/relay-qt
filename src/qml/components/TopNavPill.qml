import QtQuick

Rectangle {
    id: root
    required property var theme
    property string activeTab: "movies"
    property bool searchExpanded: false
    property string searchText: ""
    property bool refreshing: false
    property bool scrolled: false
    property bool splitEligible: false

    property bool ready: false

    signal tabSelected(string tabId)
    signal searchTextEdited(string text)
    signal refreshRequested()
    signal moveFocusDownRequested()

    readonly property var tabModel: [
        { id: "home", label: "Home" },
        { id: "movies", label: "Movies" },
        { id: "shows", label: "Shows" },
        { id: "settings", label: "Settings" }
    ]

    readonly property int activeTabIndex: {
        for (var i = 0; i < tabModel.length; ++i) {
            if (tabModel[i].id === root.activeTab) return i;
        }
        return 0;
    }

    readonly property bool compact: parent ? parent.width < 640 : false
    readonly property bool splitMode: root.splitEligible && !root.scrolled
    readonly property bool compactHeight: root.scrolled && !root.splitMode
    readonly property int edgeMargin: compact ? 16 : 24
    readonly property int maxPillWidth: parent ? Math.max(260, parent.width - edgeMargin * 2) : 960

    readonly property int outerPad: splitMode ? 0 : (compactHeight ? 4 : 6)
    readonly property int navPad: splitMode ? 5 : (compactHeight ? 2 : 3)
    readonly property int actionsPad: splitMode ? 4 : 0
    readonly property int actionSpacing: splitMode ? 6 : 4
    readonly property int tabSpacing: compact ? 2 : 4

    readonly property int outerHeight: splitMode
        ? Math.max(40, theme.sp(44))
        : (compactHeight ? Math.max(36, theme.sp(38)) : Math.max(40, theme.sp(42)))
    readonly property int tabHeight: splitMode
        ? Math.max(30, theme.sp(34))
        : (compactHeight ? Math.max(26, theme.sp(30)) : Math.max(28, theme.sp(32)))
    readonly property int btnSize: Math.max(28, tabHeight)
    readonly property int searchHeight: Math.max(26, tabHeight)

    readonly property int navCapsuleWidth: tabRow.implicitWidth + navPad * 2
    readonly property int baseActionsWidth: actionsPad * 2 + btnSize * 2 + actionSpacing
    readonly property int searchGap: root.searchExpanded ? actionSpacing : 0
    readonly property int unifiedGap: compactHeight ? 6 : 12

    readonly property int maxSearchAvailable: Math.max(
        72, maxPillWidth - navCapsuleWidth - baseActionsWidth - (splitMode ? 32 : unifiedGap + outerPad * 2 + 16))
    readonly property int desiredSearchW: root.compact
        ? Math.min(124, maxSearchAvailable)
        : (root.splitMode ? Math.min(240, maxSearchAvailable)
                          : (root.compactHeight ? Math.min(176, maxSearchAvailable) : Math.min(196, maxSearchAvailable)))
    readonly property int searchTargetW: root.searchExpanded ? desiredSearchW : 0
    readonly property int targetActionsWidth: baseActionsWidth + (root.searchExpanded ? (desiredSearchW + actionSpacing) : 0)
    readonly property int unifiedWidth: Math.min(maxPillWidth, navCapsuleWidth + unifiedGap + targetActionsWidth + outerPad * 2)

    width: splitMode ? maxPillWidth : unifiedWidth
    height: outerHeight
    radius: splitMode ? Math.round(outerHeight / 2) : Math.round(height / 2)
    color: splitMode ? "transparent" : theme.navPillBg
    border.color: splitMode ? "transparent" : "#40FFFFFF"
    border.width: splitMode ? 0 : 1
    clip: false

    Component.onCompleted: Qt.callLater(function() { root.ready = true; })

    Behavior on width {
        enabled: root.ready
        SpringAnimation {
            spring: 3.4
            damping: 0.30
            epsilon: 0.35
        }
    }
    Behavior on height {
        enabled: root.ready
        SpringAnimation {
            spring: 4.5
            damping: 0.36
            epsilon: 0.25
        }
    }
    Behavior on color {
        enabled: root.ready
        ColorAnimation {
            duration: 280
            easing.type: Easing.OutCubic
        }
    }
    Behavior on border.color {
        enabled: root.ready
        ColorAnimation {
            duration: 240
            easing.type: Easing.OutCubic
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
        if (searchInput.activeFocus) {
            root.moveFocusDownRequested();
            if (searchInput.activeFocus) {
                searchBtn.forceActiveFocus();
            }
        }
        searchInput.text = "";
        root.searchExpanded = false;
    }

    // Left Navigation Capsule
    Rectangle {
        id: navCapsule
        objectName: "topNavLeftCapsule"
        anchors.left: parent.left
        anchors.leftMargin: root.outerPad
        anchors.verticalCenter: parent.verticalCenter
        width: root.navCapsuleWidth
        height: root.tabHeight + root.navPad * 2
        radius: height / 2
        color: root.splitMode ? theme.navPillBg : "#16000000"
        border.color: root.splitMode ? "#40FFFFFF" : "transparent"
        border.width: root.splitMode ? 1 : 0

        Behavior on anchors.leftMargin {
            enabled: root.ready
            SpringAnimation {
                spring: 3.4
                damping: 0.30
                epsilon: 0.25
            }
        }
        Behavior on color {
            enabled: root.ready
            ColorAnimation { duration: 280; easing.type: Easing.OutCubic }
        }
        Behavior on border.color {
            enabled: root.ready
            ColorAnimation { duration: 240; easing.type: Easing.OutCubic }
        }

        Item {
            id: tabStrip
            anchors.centerIn: parent
            width: tabRow.implicitWidth
            height: root.tabHeight

            // Bouncy shared active tab pill (mirrors Framer Motion layoutId)
            Rectangle {
                id: activeTabIndicator
                objectName: "topNavActiveIndicator"
                readonly property Item targetTab: tabRepeater.count > root.activeTabIndex
                                                  ? tabRepeater.itemAt(root.activeTabIndex)
                                                  : null
                visible: targetTab !== null && width > 0
                x: targetTab ? targetTab.x : 0
                y: targetTab ? targetTab.y : 0
                width: targetTab ? targetTab.width : 0
                height: targetTab ? targetTab.height : root.tabHeight
                radius: height / 2
                color: theme.navActivePill
                border.color: theme.usingHeroAccent ? theme.selectionRing : "transparent"
                border.width: theme.usingHeroAccent ? 1.5 : 0
                z: 0

                Behavior on x {
                    enabled: root.ready
                    SpringAnimation {
                        spring: 4.8
                        damping: 0.32
                        epsilon: 0.25
                    }
                }
                Behavior on width {
                    enabled: root.ready
                    SpringAnimation {
                        spring: 4.8
                        damping: 0.32
                        epsilon: 0.25
                    }
                }
                Behavior on height {
                    enabled: root.ready
                    SpringAnimation {
                        spring: 4.8
                        damping: 0.34
                        epsilon: 0.25
                    }
                }
            }

            Row {
                id: tabRow
                spacing: root.tabSpacing
                z: 1

                Repeater {
                    id: tabRepeater
                    model: root.tabModel

                    delegate: Rectangle {
                        id: tabBtn
                        required property int index
                        required property var modelData
                        readonly property bool isActive: root.activeTab === modelData.id

                        readonly property int tabPad: root.compact
                            ? Math.max(8, Math.round(12 / Math.max(1.0, theme.uiScale)))
                            : (root.compactHeight ? theme.sp(22) : theme.sp(26))
                        width: Math.max(root.compact ? 44 : (root.compactHeight ? theme.sp(60) : theme.sp(68)),
                                        tabLabel.implicitWidth + tabPad)
                        height: root.tabHeight
                        radius: height / 2
                        color: (!isActive && tabHover.containsMouse) ? "#24000000" : "transparent"
                        border.color: tabBtn.activeFocus
                                      ? (theme.usingHeroAccent ? theme.selectionRing : (isActive ? "#FFFFFF" : "#B0000000"))
                                      : "transparent"
                        border.width: tabBtn.activeFocus ? 2 : 0
                        scale: tabHover.pressed ? 0.95 : 1.0
                        activeFocusOnTab: true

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

                        Behavior on width {
                            enabled: root.ready
                            SpringAnimation { spring: 4.5; damping: 0.34; epsilon: 0.25 }
                        }
                        Behavior on color { ColorAnimation { duration: theme.animFast } }
                        Behavior on scale {
                            SpringAnimation { spring: 6.0; damping: 0.35; epsilon: 0.01 }
                        }

                        Text {
                            id: tabLabel
                            anchors.centerIn: parent
                            text: modelData.label
                            textFormat: Text.PlainText
                            color: isActive ? theme.navActiveText : theme.navInactiveText
                            font.family: theme.fontFamilyHeading
                            font.pixelSize: root.compact ? 12 : (root.compactHeight ? theme.sp(13) : theme.sp(14))
                            font.weight: Font.Bold
                            Behavior on color { ColorAnimation { duration: theme.animFast } }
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
            }
        }
    }

    // Right Controls Capsule (Search expand/contract + Refresh)
    Rectangle {
        id: actionsCapsule
        objectName: "topNavRightCapsule"
        anchors.right: parent.right
        anchors.rightMargin: root.outerPad
        anchors.verticalCenter: parent.verticalCenter
        width: actionsRow.implicitWidth + root.actionsPad * 2
        height: root.tabHeight + root.actionsPad * 2
        radius: height / 2
        color: root.splitMode ? theme.navPillBg : "transparent"
        border.color: root.splitMode ? "#40FFFFFF" : "transparent"
        border.width: root.splitMode ? 1 : 0

        Behavior on anchors.rightMargin {
            enabled: root.ready
            SpringAnimation {
                spring: 3.4
                damping: 0.30
                epsilon: 0.25
            }
        }
        Behavior on color {
            enabled: root.ready
            ColorAnimation { duration: 280; easing.type: Easing.OutCubic }
        }
        Behavior on border.color {
            enabled: root.ready
            ColorAnimation { duration: 240; easing.type: Easing.OutCubic }
        }

        Row {
            id: actionsRow
            anchors.centerIn: parent
            spacing: root.actionSpacing

            Rectangle {
                id: searchBox
                objectName: "topNavSearchBox"
                visible: width > 1 || root.searchExpanded
                width: root.searchTargetW
                height: root.searchHeight
                radius: height / 2
                color: "#CC030303"
                border.color: searchInput.activeFocus ? theme.selectionRing : "#40FFFFFF"
                border.width: searchInput.activeFocus ? 2 : 1
                opacity: root.searchExpanded ? 1.0 : 0.0
                clip: true

                Behavior on width {
                    enabled: root.ready
                    SpringAnimation {
                        spring: 4.4
                        damping: 0.31
                        epsilon: 0.35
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
                    objectName: "topNavSearchInput"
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
                width: root.btnSize
                height: root.btnSize
                radius: height / 2
                color: searchBtnHover.containsMouse ? "#28000000" : "transparent"
                border.color: searchBtn.activeFocus ? (theme.usingHeroAccent ? theme.selectionRing : "#FF000000") : "transparent"
                border.width: searchBtn.activeFocus ? 2 : 0
                scale: searchBtnHover.pressed ? 0.90 : 1.0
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
                    SpringAnimation { spring: 6.0; damping: 0.35; epsilon: 0.01 }
                }

                MaterialIcon {
                    anchors.centerIn: parent
                    icon: "search"
                    size: root.compactHeight ? 17 : 19
                    color: theme.navInactiveText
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
                width: root.btnSize
                height: root.btnSize
                radius: height / 2
                color: syncBtnHover.containsMouse ? "#28000000" : "transparent"
                border.color: refreshBtn.activeFocus ? (theme.usingHeroAccent ? theme.selectionRing : "#FF000000") : "transparent"
                border.width: refreshBtn.activeFocus ? 2 : 0
                scale: syncBtnHover.pressed ? 0.90 : 1.0
                activeFocusOnTab: true

                Keys.onLeftPressed: searchBtn.forceActiveFocus()
                Keys.onDownPressed: root.moveFocusDownRequested()
                Keys.onReturnPressed: if (!root.refreshing) root.refreshRequested()
                Keys.onEnterPressed: if (!root.refreshing) root.refreshRequested()
                Keys.onSpacePressed: if (!root.refreshing) root.refreshRequested()

                Behavior on color { ColorAnimation { duration: theme.animFast } }
                Behavior on scale {
                    SpringAnimation { spring: 6.0; damping: 0.35; epsilon: 0.01 }
                }

                MaterialIcon {
                    anchors.centerIn: parent
                    icon: "refresh"
                    size: root.compactHeight ? 17 : 19
                    color: theme.navInactiveText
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
}
