import QtQuick
import QtQuick.Effects

Item {
    id: root
    property url source: ""
    property real radius: 18
    property int fillMode: Image.PreserveAspectCrop
    property bool asynchronous: true
    property bool cache: true
    property size sourceSize: Qt.size(0, 0)
    property int verticalAlignment: Image.AlignVCenter

    readonly property bool useMask: root.radius > 0 && String(root.source).indexOf("image://thumb/r=") !== 0

    Image {
        id: img
        anchors.fill: parent
        source: root.source
        fillMode: root.fillMode
        verticalAlignment: root.verticalAlignment
        asynchronous: root.asynchronous
        cache: root.cache
        sourceSize: root.sourceSize
        visible: !root.useMask && img.status === Image.Ready
        layer.enabled: root.useMask
    }

    Rectangle {
        id: maskRect
        anchors.fill: parent
        radius: root.radius
        visible: false
        layer.enabled: root.useMask
    }

    MultiEffect {
        anchors.fill: parent
        source: img
        maskEnabled: true
        maskSource: maskRect
        visible: root.useMask && img.status === Image.Ready
    }
}
