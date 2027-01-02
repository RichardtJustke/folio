import QtQuick
import QtQuick.Controls
import Folio

// Prateleira no rodapé: solte arquivos de qualquer pasta aqui e leve todos de uma vez para outra.
Item {
    id: root

    required property Shelf shelf
    required property FileOps ops
    property string dest: "" // pasta aberta; "" = não dá para colar aqui
    property bool opened: false

    signal closeRequested
    signal reveal(string path)
    signal transferAll(bool move)

    readonly property int barHeight: 92
    height: opened ? barHeight : 0
    visible: height > 0
    clip: true
    Behavior on height { NumberAnimation { duration: Theme.dur(200); easing.type: Easing.OutCubic } }

    // arraste para fora: um item, ou todos pela alça
    function startDrag(area, entries) {
        proxy.Drag.mimeData = { "text/uri-list": root.ops.uriList(entries.map(e => e.path)) }
        proxy.Drag.hotSpot = Qt.point(62, 64)
        ghost.render(entries[0], entries, entries.length, url => {
            if (!area.drag.active) return
            proxy.Drag.imageSource = url
            proxy.Drag.active = true
        })
    }
    property int dragRound: 0 // religa as áreas de arraste (o arraste nativo engole o "soltar")
    Item {
        id: proxy
        width: 1; height: 1
        Drag.dragType: Drag.Automatic
        Drag.supportedActions: Qt.CopyAction | Qt.MoveAction
        Drag.proposedAction: Qt.MoveAction
        Drag.onDragFinished: { proxy.Drag.active = false; proxy.x = 0; proxy.y = 0; root.dragRound++; root.shelf.refresh() }
    }
    DragGhost { id: ghost }

    component DragArea: MouseArea {
        id: da
        property var dragged: []
        readonly property int round: root.dragRound
        onRoundChanged: { enabled = false; enabled = true }
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        drag.target: proxy
        drag.threshold: 8
        Connections {
            target: da.drag
            function onActiveChanged() { if (da.drag.active && da.dragged.length) root.startDrag(da, da.dragged) }
        }
    }

    component Pill: Rectangle {
        property alias text: label.text
        signal clicked
        width: label.implicitWidth + 22; height: 26; radius: 13
        opacity: enabled ? 1 : 0.4
        color: pillArea.containsMouse ? Theme.buttonHover : Theme.buttonBg
        Text { id: label; anchors.centerIn: parent; color: Theme.text; font.pixelSize: 12 }
        MouseArea { id: pillArea; anchors.fill: parent; hoverEnabled: true; onClicked: parent.clicked() }
    }

    Rectangle {
        width: parent.width
        height: root.barHeight - 4
        radius: Theme.radius - 4
        color: drop.containsDrag ? Theme.accentGlow : Theme.contentBacking
        border.width: 1
        border.color: drop.containsDrag ? Theme.accent : Theme.border

        DropArea {
            id: drop
            anchors.fill: parent
            onDropped: d => {
                if (!d.hasUrls) return
                root.shelf.addUrls(d.urls)
                d.accept(Qt.CopyAction) // só anota o caminho; a origem não apaga nada
            }
        }

        Item { // alça: leva tudo
            id: handle
            anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
            width: 92
            Column {
                anchors.centerIn: parent
                spacing: 5
                Image {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 22; height: 22
                    sourceSize: Qt.size(44, 44)
                    source: Theme.icon("shelf-symbolic", handleArea.containsMouse && root.shelf.count ? Theme.accent : Theme.textDim)
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: root.shelf.count ? Theme.itemsLabel(root.shelf.count) : "Prateleira"
                    color: Theme.textDim
                    font.pixelSize: 11
                }
            }
            DragArea {
                id: handleArea
                dragged: root.shelf.entries.filter(e => !e.missing)
                cursorShape: root.shelf.count ? Qt.OpenHandCursor : Qt.ArrowCursor
                ToolTip.visible: containsMouse && root.shelf.count > 0
                ToolTip.delay: 600
                ToolTip.text: "Arraste para levar tudo"
            }
        }

        Text {
            visible: root.shelf.count === 0
            anchors { left: handle.right; right: buttons.left; verticalCenter: parent.verticalCenter; rightMargin: 12 }
            text: "Solte arquivos aqui para juntar de várias pastas e levar todos de uma vez"
            color: Theme.textFaint
            font.pixelSize: 12
            elide: Text.ElideRight
        }

        ListView {
            id: list
            anchors { left: handle.right; right: buttons.left; top: parent.top; bottom: parent.bottom; rightMargin: 12 }
            orientation: ListView.Horizontal
            clip: true
            spacing: 4
            model: root.shelf.entries
            boundsBehavior: Flickable.StopAtBounds
            WheelHandler { // a roda do mouse também anda para o lado
                acceptedDevices: PointerDevice.Mouse
                onWheel: e => list.contentX = Math.max(0, Math.min(list.contentWidth - list.width, list.contentX - e.angleDelta.y))
            }
            delegate: Item {
                id: chip
                required property var modelData
                width: 76
                height: ListView.view.height
                opacity: modelData.missing ? 0.4 : 1
                Rectangle { anchors { fill: parent; topMargin: 5; bottomMargin: 5 } radius: 8; color: chipArea.containsMouse || off.containsMouse ? Theme.hover : "transparent" }
                Item {
                    id: picture
                    anchors { top: parent.top; topMargin: 11; horizontalCenter: parent.horizontalCenter }
                    width: 44; height: 42
                    FolderIcon { anchors.fill: parent; visible: chip.modelData.isDir; glyph: chip.modelData.glyph || "" }
                    Image {
                        anchors.fill: parent
                        visible: !chip.modelData.isDir
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        sourceSize: chip.modelData.thumb ? Qt.size(256, 256) : Qt.size(88, 88)
                        source: chip.modelData.isDir ? "" : chip.modelData.thumb ? "image://thumb/" + chip.modelData.thumb
                              : Settings.fileIcons === "system" ? Theme.icon(chip.modelData.icon) + "&pack=0" : Theme.fileIcon(chip.modelData.icon, chip.modelData.name)
                    }
                }
                Text {
                    anchors { left: parent.left; right: parent.right; top: picture.bottom; topMargin: 4; leftMargin: 5; rightMargin: 5 }
                    horizontalAlignment: Text.AlignHCenter
                    text: chip.modelData.name
                    textFormat: Text.PlainText
                    color: Theme.text
                    font.pixelSize: 11
                    elide: Text.ElideMiddle
                }
                DragArea {
                    id: chipArea
                    dragged: chip.modelData.missing ? [] : [chip.modelData]
                    onDoubleClicked: root.reveal(chip.modelData.path)
                    ToolTip.visible: containsMouse
                    ToolTip.delay: 600
                    ToolTip.text: chip.modelData.path + (chip.modelData.missing ? "\nDisco desconectado" : "")
                }
                Rectangle {
                    visible: chipArea.containsMouse || off.containsMouse
                    anchors { right: parent.right; top: parent.top; rightMargin: 4; topMargin: 8 }
                    width: 18; height: 18; radius: 9
                    color: Theme.menuBg
                    border.width: 1
                    border.color: Theme.border
                    Image { anchors.centerIn: parent; width: 9; height: 9; sourceSize: Qt.size(18, 18); source: Theme.icon("window-close-symbolic", Theme.text) }
                    MouseArea { id: off; anchors.fill: parent; hoverEnabled: true; onClicked: root.shelf.remove(chip.modelData.path) }
                }
            }
        }

        Row {
            id: buttons
            anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 6
            Pill { visible: root.shelf.count > 0; enabled: root.dest !== ""; text: "Copiar aqui"; onClicked: root.transferAll(false) }
            Pill { visible: root.shelf.count > 0; enabled: root.dest !== ""; text: "Mover aqui"; onClicked: root.transferAll(true) }
            Pill { visible: root.shelf.count > 0; text: "Limpar"; onClicked: root.shelf.clear() }
            Rectangle {
                width: 26; height: 26; radius: 13
                color: closeArea.containsMouse ? Theme.hover : "transparent"
                Image { anchors.centerIn: parent; width: 11; height: 11; sourceSize: Qt.size(22, 22); source: Theme.icon("window-close-symbolic", Theme.textDim) }
                MouseArea { id: closeArea; anchors.fill: parent; hoverEnabled: true; onClicked: root.closeRequested() }
            }
        }
    }
}
