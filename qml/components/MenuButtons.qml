import QtQuick
import QtQuick.Controls
import Folio

// Linha de botões no topo de um menu (recortar, copiar, renomear…): as ações mais usadas num clique só.
MenuItem {
    id: root

    property var buttons: [] // [{ icon, tip, danger, run() }]

    implicitHeight: visible ? 40 : 0
    leftPadding: 4
    rightPadding: 4
    hoverEnabled: false
    background: Item {}

    // pelo teclado: ←/→ escolhem, Enter aciona
    property int current: -1
    onHighlightedChanged: if (!highlighted) current = -1; else if (current < 0) current = 0
    Keys.onLeftPressed: current = Math.max(0, current - 1)
    Keys.onRightPressed: current = Math.min(buttons.length - 1, current + 1)
    onTriggered: if (current >= 0 && current < buttons.length) buttons[current].run()

    contentItem: Row {
        Repeater {
            model: root.buttons
            delegate: Item {
                id: btn
                required property var modelData
                required property int index
                width: (root.width - root.leftPadding - root.rightPadding) / Math.max(1, root.buttons.length)
                height: 36
                Rectangle {
                    anchors { fill: parent; leftMargin: 2; rightMargin: 2; topMargin: 2; bottomMargin: 2 }
                    radius: 7
                    color: area.containsMouse || (root.highlighted && root.current === btn.index) ? Theme.hover : "transparent"
                    Image {
                        anchors.centerIn: parent
                        width: 16; height: 16
                        sourceSize: Qt.size(32, 32)
                        source: Theme.icon(btn.modelData.icon, btn.modelData.danger ? Theme.danger : Theme.text)
                    }
                }
                MouseArea {
                    id: area
                    anchors.fill: parent
                    hoverEnabled: true
                    ToolTip.visible: containsMouse
                    ToolTip.text: btn.modelData.tip
                    ToolTip.delay: 300
                    onClicked: {
                        root.menu.close()
                        btn.modelData.run()
                    }
                }
            }
        }
    }
}
