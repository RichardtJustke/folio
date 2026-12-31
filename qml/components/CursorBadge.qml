import QtQuick
import Folio

// Quantos itens estão selecionados, ao lado do cursor.
Rectangle {
    id: root

    property int count: 0
    property point pointer // cursor, em coordenadas do pai
    property bool active: false

    x: Math.min(pointer.x + 14, parent.width - width - 4)
    y: Math.min(pointer.y + 16, parent.height - height - 4)
    width: Math.max(height, label.implicitWidth + 12)
    height: 22
    radius: height / 2
    color: Theme.accent
    border.width: 1.5
    border.color: "white"
    visible: opacity > 0
    opacity: active && count > 0 ? 1 : 0
    scale: opacity > 0 ? 1 : 0.6
    Behavior on opacity { NumberAnimation { duration: Theme.dur(100) } }
    onCountChanged: if (count > 0 && Theme.motion) bump.restart()

    NumberAnimation { id: bump; target: label; property: "scale"; from: 1.5; to: 1; duration: Theme.dur(180); easing.type: Easing.OutBack }

    Text {
        id: label
        anchors.centerIn: parent
        text: root.count
        color: "white"
        font.pixelSize: 12
        font.weight: Font.Bold
    }
}
