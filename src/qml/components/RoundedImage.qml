import QtQuick

Item {
    id: root
    property url source: ""
    property real radius: 18
    property int fillMode: Image.PreserveAspectCrop
    property bool asynchronous: true
    property bool cache: true
    property size sourceSize: Qt.size(0, 0)
    readonly property int status: img.status

    Image {
        id: img
        anchors.fill: parent
        source: root.source
        fillMode: root.fillMode
        asynchronous: root.asynchronous
        cache: root.cache
        visible: img.status === Image.Ready
    }
}
