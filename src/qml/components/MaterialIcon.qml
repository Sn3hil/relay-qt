import QtQuick

Item {
    id: root
    property string icon: ""
    property real size: 18
    property color color: "#FFFFFF"
    property real scaleFactor: 1.0

    readonly property real effectiveSize: Math.max(10, Math.round(size * scaleFactor))
    implicitWidth: effectiveSize
    implicitHeight: effectiveSize

    Text {
        anchors.centerIn: parent
        text: root.icon
        textFormat: Text.PlainText
        color: root.color
        font.family: "Material Symbols Rounded"
        font.pixelSize: root.effectiveSize
        font.variableAxes: ({ "FILL": 1.0 })
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        renderType: Text.QtRendering
    }
}
