import QtQuick
import Folio

// Imagem que segue o cursor ao arrastar: até 3 itens empilhados (com a miniatura, quando há),
// a quantidade em destaque e o nome. Fica fora da vista; render() a captura para o Drag.
Item {
    id: root

    property var entries: [] // o item arrastado primeiro
    property int count: 0
    property int loading: 0  // miniaturas ainda não carregadas

    readonly property int side: 96
    width: side + 44; height: side + 52
    x: -20000 // fora da vista, também com a janela dividida (grabToImage precisa do item visível na cena)

    function render(first, all, total, done) {
        const rest = all.filter(e => e.path !== first.path)
        entries = [first].concat(rest).slice(0, 3)
        count = total
        wait.tries = 0
        wait.done = done
        wait.restart()
    }

    Timer { // espera as miniaturas antes de capturar (no máximo ~300ms)
        id: wait
        property int tries: 0
        property var done: null
        interval: 20
        repeat: true
        onTriggered: {
            if (root.loading > 0 && ++tries < 15) return
            stop()
            const cb = done
            root.grabToImage(r => cb(r.url))
        }
    }

    component Tile: Item {
        id: tile
        property var entry: ({})
        width: root.side; height: root.side
        Rectangle { // sombra: o item parece solto no ar
            visible: photo.status !== Image.Ready && tile.entry.isDir !== true
            anchors { fill: parent; margins: 12; topMargin: 18; bottomMargin: 6 }
            radius: 14
            color: Qt.rgba(0, 0, 0, 0.30)
        }
        FolderIcon {
            visible: tile.entry.isDir === true
            anchors.fill: parent
            glyph: tile.entry.glyph || ""
        }
        Image {
            visible: tile.entry.isDir !== true && photo.status !== Image.Ready
            anchors.fill: parent
            anchors.margins: 6
            sourceSize: Qt.size(192, 192)
            source: tile.entry.icon && tile.entry.isDir !== true
                    ? Settings.fileIcons === "system" ? Theme.icon(tile.entry.icon) + "&pack=0" : Theme.fileIcon(tile.entry.icon, tile.entry.name)
                    : ""
        }
        Rectangle { // moldura da miniatura
            visible: photo.status === Image.Ready
            anchors.centerIn: parent
            width: photo.paintedWidth + 8; height: photo.paintedHeight + 8
            radius: 5
            color: "white"
        }
        Image {
            id: photo
            property bool counted: false
            anchors.fill: parent
            anchors.margins: 8
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            sourceSize: Qt.size(256, 256)
            source: tile.entry.thumb ? "image://thumb/" + tile.entry.thumb : ""
            function track() {
                const busy = status === Image.Loading
                if (busy === counted) return
                counted = busy
                root.loading += busy ? 1 : -1
            }
            onStatusChanged: track()
            Component.onCompleted: track()
            Component.onDestruction: if (counted) root.loading -= 1
        }
    }

    // de trás para a frente: os de trás giram e se afastam
    Repeater {
        model: root.entries.length
        delegate: Tile {
            required property int index
            readonly property int depth: root.entries.length - 1 - index // 0 = frente
            entry: root.entries[depth]
            x: 14 + depth * 10
            y: 16 - depth * 7
            z: -depth
            rotation: depth === 0 ? -4 : depth * 7
            opacity: depth === 0 ? 0.97 : depth === 1 ? 0.9 : 0.8
        }
    }

    Rectangle { // quantidade: bolinha em destaque no canto de cima
        x: root.side + 14 - width / 2
        y: 2
        z: 10
        width: Math.max(28, countText.implicitWidth + 14); height: 28; radius: 14
        color: Theme.accent
        border.width: 2
        border.color: "white"
        Text {
            id: countText
            anchors.centerIn: parent
            text: root.count
            color: "white"
            font.pixelSize: 14
            font.weight: Font.Bold
        }
    }

    Rectangle { // nome (ou "N itens")
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        z: 10
        width: Math.min(root.width, nameText.implicitWidth + 16); height: 22; radius: 11
        color: Qt.rgba(0, 0, 0, 0.72)
        Text {
            id: nameText
            anchors.centerIn: parent
            width: Math.min(root.width - 16, implicitWidth)
            elide: Text.ElideMiddle
            text: root.count === 1 && root.entries.length ? root.entries[0].name : root.count + " itens"
            color: "white"
            font.pixelSize: 11
        }
    }
}
