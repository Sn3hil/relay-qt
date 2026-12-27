import QtQuick

Item {
    id: root
    required property var theme
    required property ListView targetList
    property var outerFlickable: null
    property bool allowVerticalWheelFallback: false

    readonly property bool overflows: Boolean(targetList) && targetList.contentWidth > (targetList.width + 4)
    readonly property bool canScrollLeft: overflows && !targetList.atXBeginning
    readonly property bool canScrollRight: overflows && !targetList.atXEnd

    function clampedX(x) {
        if (!targetList) return 0;
        var minX = targetList.originX;
        var maxX = Math.max(minX, minX + targetList.contentWidth - targetList.width);
        return Math.max(minX, Math.min(maxX, x));
    }

    function scrollToX(nextX) {
        if (!targetList) return;
        scrollAnim.stop();
        scrollAnim.from = targetList.contentX;
        scrollAnim.to = clampedX(nextX);
        if (Math.abs(scrollAnim.to - scrollAnim.from) > 0.5) {
            scrollAnim.start();
        }
    }

    function scrollPage(direction) {
        if (!targetList) return;
        var step = Math.max(220, targetList.width * 0.72);
        var currentTarget = scrollAnim.running ? scrollAnim.to : targetList.contentX;
        scrollToX(currentTarget + direction * step);
    }

    function ensureIndexVisible(idx, itemWidthHint, spacingHint) {
        if (!targetList || idx < 0 || idx >= targetList.count) return;
        targetList.positionViewAtIndex(idx, ListView.Contain);
        if (itemWidthHint > 0) {
            var approxLeft = targetList.originX + idx * (itemWidthHint + spacingHint);
            var approxRight = approxLeft + itemWidthHint;
            var viewLeft = targetList.contentX;
            var viewRight = viewLeft + targetList.width;
            if (approxLeft < viewLeft + 24) {
                scrollToX(approxLeft - 24);
            } else if (approxRight > viewRight - 24) {
                scrollToX(approxRight - targetList.width + 24);
            }
        }
    }

    Connections {
        target: root.targetList
        function onMovementStarted() {
            scrollAnim.stop();
        }
    }

    NumberAnimation {
        id: scrollAnim
        target: root.targetList
        property: "contentX"
        duration: theme.animSlide
        easing.type: Easing.BezierSpline
        easing.bezierCurve: theme.curveEnter
    }

    // Non-blocking wheel handler without cursorShape override (preserves card hover cursors underneath)
    WheelHandler {
        target: null
        acceptedModifiers: Qt.KeyboardModifierMask
        onWheel: function(wheel) {
            if (!root.targetList || (wheel.modifiers & Qt.ControlModifier)) {
                wheel.accepted = false;
                return;
            }
            var dx = wheel.angleDelta.x !== 0 ? wheel.angleDelta.x
                   : (wheel.pixelDelta.x !== 0 ? wheel.pixelDelta.x * 2 : 0);
            var dy = wheel.angleDelta.y !== 0 ? wheel.angleDelta.y
                   : (wheel.pixelDelta.y !== 0 ? wheel.pixelDelta.y * 2 : 0);

            var useHorizontalDelta = 0;
            if (Math.abs(dx) > Math.abs(dy) || Math.abs(dx) >= 8) {
                useHorizontalDelta = -dx;
            } else if ((wheel.modifiers & Qt.ShiftModifier) && dy !== 0) {
                useHorizontalDelta = -dy;
            } else if (root.allowVerticalWheelFallback && dy !== 0 && root.overflows) {
                var canOuterScroll = root.outerFlickable && (root.outerFlickable.contentHeight > root.outerFlickable.height + 6);
                var atBottom = !root.outerFlickable || root.outerFlickable.atYEnd;
                if (!canOuterScroll || (dy < 0 && atBottom) || (dy > 0 && atBottom && !root.targetList.atXBeginning)) {
                    useHorizontalDelta = -dy;
                }
            }

            if (useHorizontalDelta !== 0) {
                wheel.accepted = true;
                var cur = scrollAnim.running ? scrollAnim.to : root.targetList.contentX;
                root.scrollToX(cur + useHorizontalDelta * 1.45);
            } else {
                wheel.accepted = false;
            }
        }
    }

    Rectangle {
        id: leftArrowBtn
        anchors.left: parent.left
        anchors.leftMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(34, theme.sp(38))
        height: width
        radius: width / 2
        color: leftHover.containsMouse ? "#EB202026" : "#C4141416"
        border.color: leftHover.containsMouse ? theme.selectionRing : "#40FFFFFF"
        border.width: leftHover.containsMouse ? 1.5 : 1
        opacity: root.canScrollLeft ? 1.0 : 0.0
        visible: opacity > 0.01
        scale: leftHover.pressed ? 0.90 : (leftHover.containsMouse ? 1.06 : 1.0)
        z: 10

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animFast
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }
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
            icon: "chevron_left"
            size: 22
            scaleFactor: theme.uiScale
            color: "#FFFFFF"
        }

        MouseArea {
            id: leftHover
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.scrollPage(-1)
        }
    }

    Rectangle {
        id: rightArrowBtn
        anchors.right: parent.right
        anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(34, theme.sp(38))
        height: width
        radius: width / 2
        color: rightHover.containsMouse ? "#EB202026" : "#C4141416"
        border.color: rightHover.containsMouse ? theme.selectionRing : "#40FFFFFF"
        border.width: rightHover.containsMouse ? 1.5 : 1
        opacity: root.canScrollRight ? 1.0 : 0.0
        visible: opacity > 0.01
        scale: rightHover.pressed ? 0.90 : (rightHover.containsMouse ? 1.06 : 1.0)
        z: 10

        Behavior on opacity {
            NumberAnimation {
                duration: theme.animFast
                easing.type: Easing.BezierSpline
                easing.bezierCurve: theme.curveStandard
            }
        }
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
            icon: "chevron_right"
            size: 22
            scaleFactor: theme.uiScale
            color: "#FFFFFF"
        }

        MouseArea {
            id: rightHover
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.scrollPage(1)
        }
    }
}
