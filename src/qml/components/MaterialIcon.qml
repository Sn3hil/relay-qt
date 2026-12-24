import QtQuick

Item {
    id: root
    property string icon: ""
    property real size: 18
    property color color: "#FFFFFF"
    property real scaleFactor: 1.0
    property bool filled: true

    readonly property real effectiveSize: Math.max(10, Math.round(size * scaleFactor))
    implicitWidth: effectiveSize
    implicitHeight: effectiveSize

    FontLoader {
        id: materialSymbolsFont
        source: Qt.resolvedUrl("../assets/fonts/MaterialSymbolsRounded.ttf")
    }

    Text {
        anchors.centerIn: parent
        text: root.icon
        textFormat: Text.PlainText
        color: root.color
        font.family: materialSymbolsFont.name.length > 0
                     ? materialSymbolsFont.name
                     : "Material Symbols Rounded"
        font.pixelSize: root.effectiveSize
        font.variableAxes: root.filled ? ({ "FILL": 1.0 }) : ({ "FILL": 0.0 })
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        renderType: Text.QtRendering
    }
}
