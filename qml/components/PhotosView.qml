import QtQuick
import QtQuick.Controls
import Folio

// Vista Fotos: mosaico sem cortes das imagens e vídeos da pasta, por mês. Ctrl+roda muda o tamanho.
Item {
    id: root

    required property var view // FileGrid: seleção, menus e arraste são os dele
    readonly property FileModel fileModel: view.fileModel
    property alias rows: photos
    property alias contentItem: list.contentItem

    function step(dx, dy, extend) {
        const next = photos.neighbor(fileModel.currentIndex, dx, dy)
        if (next >= 0) fileModel.select(next, extend ? Qt.ControlModifier : 0)
    }
    function showCurrent() {
        const r = photos.rowOf(fileModel.currentIndex)
        if (r >= 0) list.positionViewAtIndex(r, ListView.Contain)
    }

    PhotoRows {
        id: photos
        source: root.fileModel
        active: root.visible
        width: list.width
        rowHeight: Math.max(90, Settings.iconSize * 2.2)
    }

    MouseArea { // clique no vazio: limpa a seleção; direito: menu da pasta
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: e => {
            root.view.forceActiveFocus()
            root.fileModel.clearSelection()
            if (e.button === Qt.RightButton) root.view.openBackgroundMenu()
        }
    }

    ListView {
        id: list
        anchors.fill: parent
        clip: true
        model: photos
        reuseItems: true
        cacheBuffer: 800
        boundsBehavior: Flickable.StopAtBounds
        topMargin: 4
        bottomMargin: 16
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        WheelHandler {
            acceptedModifiers: Qt.ControlModifier
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: e => Settings.iconSize = Settings.iconSize + (e.angleDelta.y > 0 ? 12 : -12)
        }

        delegate: Item {
            id: row
            required property string title
            required property var cells
            required property real rowHeight
            property bool live: true
            ListView.onPooled: live = false
            ListView.onReused: live = true
            width: ListView.view.width
            height: title ? header.height : rowHeight + 4

            Loader {
                id: header
                active: row.title !== ""
                width: parent.width
                sourceComponent: SectionHeader { title: row.title }
            }
            Repeater {
                model: row.cells.length
                Item {
                    id: cell
                    required property int index
                    readonly property var info: row.cells[index] ?? ({ x: 0, width: 0, entry: { path: "", index: -1, thumb: "" } })
                    readonly property var entry: info.entry
                    readonly property bool selected: root.fileModel.selectionRevision >= 0 && root.fileModel.isSelected(entry.index)
                    x: info.x
                    width: info.width
                    height: row.rowHeight

                    Rectangle { anchors.fill: parent; color: Theme.overlay(0.06); visible: pic.status !== Image.Ready }
                    Image {
                        id: pic
                        anchors.fill: parent
                        source: cell.entry.thumb ? "image://thumb/" + cell.entry.thumb : ""
                        sourceSize: Qt.size(512, 512)
                        fillMode: Image.PreserveAspectCrop // a célula já tem a proporção da foto
                        asynchronous: true
                        cache: false
                        opacity: root.view.ops.cutPaths.includes(cell.entry.path) ? 0.45 : 1
                    }
                    Rectangle { // vídeo
                        visible: (cell.entry.mime || "").startsWith("video/")
                        anchors { left: parent.left; bottom: parent.bottom; margins: 6 }
                        width: 24; height: 24; radius: 12
                        color: Qt.rgba(0, 0, 0, 0.55)
                        Image { anchors.centerIn: parent; width: 12; height: 12; sourceSize: Qt.size(24, 24); source: Theme.icon("media-playback-start-symbolic", "#ffffff") }
                    }
                    Rectangle { // nome ao passar o mouse
                        visible: interaction.hovered
                        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                        height: 24
                        color: Qt.rgba(0, 0, 0, 0.55)
                        Text {
                            anchors { fill: parent; leftMargin: 8; rightMargin: 8 }
                            verticalAlignment: Text.AlignVCenter
                            text: cell.entry.name ?? ""
                            textFormat: Text.PlainText
                            color: "white"
                            font.pixelSize: 11
                            elide: Text.ElideMiddle
                        }
                    }
                    Rectangle {
                        anchors.fill: parent
                        color: cell.selected ? Theme.tint(Theme.accent, 0.18) : "transparent"
                        border.width: cell.selected ? 3 : 0
                        border.color: Theme.accent
                    }
                    FileInteraction {
                        id: interaction
                        entry: cell.entry
                        view: root.view
                        live: row.live
                    }
                }
            }
        }
    }

    Text {
        anchors.centerIn: parent
        visible: photos.count === 0 && !root.fileModel.loading
        text: photos.measuring ? "Lendo as fotos…" : "Nenhuma foto ou vídeo nesta pasta"
        color: Theme.textFaint
        font.pixelSize: 14
    }
}
