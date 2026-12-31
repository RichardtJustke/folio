import QtQuick
import QtQuick.Controls
import Folio

// Limpeza de disco (folio:cleanup): o que ocupa mais espaço, por pasta ou por arquivo, para apagar.
Item {
    id: root

    required property FileOps ops

    signal reveal(string path)
    signal requestTrash(var paths)
    signal requestPurge(var paths)
    signal requestEmptyTrash

    property string scope: Settings.home
    property string folder: scope // pasta aberta na aba "Pastas"
    property bool showFiles: false
    property var picked: ({}) // path → {path, size}
    property var pending: []  // o que foi mandado apagar e ainda não foi descontado

    readonly property var rows: scan.revision < 1 || scan.scanning ? []
                                : showFiles ? scan.biggestFiles : (scan.revision, scan.children(folder))
    readonly property var pickedList: Object.values(picked)
    readonly property real pickedSize: pickedList.reduce((sum, it) => sum + it.size, 0)
    readonly property real largest: rows.length ? Math.max(1, rows[0].size) : 1

    function rescan() {
        picked = ({})
        pending = []
        folder = scope
        scan.scan(scope)
    }
    function toggle(item) {
        const next = Object.assign({}, picked)
        if (next[item.path]) delete next[item.path]
        else next[item.path] = { path: item.path, size: item.size }
        picked = next
    }
    function remove(permanent) {
        const paths = pickedList.map(i => i.path)
        pending = pending.concat(pickedList)
        if (permanent) root.requestPurge(paths)
        else { root.requestTrash(paths); picked = ({}) }
    }
    function settle() {
        if (!pending.length) return
        scan.forget(pending)
        const next = Object.assign({}, picked)
        for (const p in next) if (!ops.exists(p)) delete next[p]
        picked = next
    }

    DiskScan { id: scan }
    Component.onCompleted: rescan()
    Connections {
        target: root.ops
        function onFinished() { root.settle() }
        function onErrorOccurred() { root.settle() }
    }

    Column {
        id: head
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 18; leftMargin: 22; rightMargin: 22 }
        spacing: 10

        Text {
            text: "Limpeza de disco"
            color: Theme.text
            font.pixelSize: Theme.fontSize + 9
            font.weight: Font.Bold
        }
        Text {
            width: parent.width
            elide: Text.ElideRight
            text: scan.scanning ? "Medindo… " + scan.scanned.toLocaleString(Qt.locale(), "f", 0) + " itens"
                                : Theme.sizeLabel(scan.total) + " em " + (root.scope === Settings.home ? "sua pasta pessoal" : "todo o sistema")
                                  + "  ·  o que vai para a Lixeira só libera espaço depois de esvaziá-la"
            color: Theme.textDim
            font.pixelSize: Theme.fontSize - 1
        }
        Flow {
            width: parent.width
            spacing: 8
            DialogButton { text: "Pastas"; primary: !root.showFiles; onClicked: root.showFiles = false }
            DialogButton { text: "Arquivos grandes"; primary: root.showFiles; onClicked: root.showFiles = true }
            Item { width: 12; height: 1 }
            DialogButton {
                text: root.scope === Settings.home ? "Medir o sistema todo" : "Medir só a pasta pessoal"
                onClicked: { root.scope = root.scope === Settings.home ? "/" : Settings.home; root.rescan() }
            }
            DialogButton { text: "Medir de novo"; onClicked: root.rescan() }
            DialogButton { text: "Esvaziar Lixeira…"; onClicked: root.requestEmptyTrash() }
        }
        Row {
            visible: !root.showFiles && !scan.scanning
            spacing: 10
            DialogButton {
                visible: root.folder !== root.scope
                text: "‹ Voltar"
                onClicked: root.folder = root.ops.parentDir(root.folder)
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: root.folder
                color: Theme.textFaint
                font.pixelSize: Theme.fontSize - 1
            }
        }
    }

    BusyIndicator {
        anchors.centerIn: list
        running: scan.scanning
        visible: running
    }

    ListView {
        id: list
        anchors { left: parent.left; right: parent.right; top: head.bottom; bottom: actions.top; margins: 14; topMargin: 10 }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: root.rows
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        delegate: Rectangle {
            id: row
            required property var modelData
            readonly property bool on: root.picked[modelData.path] !== undefined
            width: ListView.view.width
            height: 46
            radius: 8
            color: on ? Theme.accentGlow : rowArea.containsMouse ? Theme.hover : "transparent"

            MouseArea {
                id: rowArea
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                cursorShape: Qt.PointingHandCursor
                // pasta abre; arquivo marca
                onClicked: e => {
                    if (e.button === Qt.RightButton) { rowMenu.item = row.modelData; rowMenu.popup(); return }
                    if (row.modelData.isDir && !root.showFiles) root.folder = row.modelData.path
                    else root.toggle(row.modelData)
                }
            }
            Rectangle { // caixa de marcar
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                width: 18; height: 18; radius: 5
                color: row.on ? Theme.accent : "transparent"
                border.width: 1
                border.color: row.on ? Theme.accent : Theme.borderStrong
                Text { anchors.centerIn: parent; visible: row.on; text: "✓"; color: "white"; font.pixelSize: 12 }
                MouseArea { anchors.fill: parent; anchors.margins: -8; onClicked: root.toggle(row.modelData) }
            }
            Image {
                id: rowIcon
                x: 40
                anchors.verticalCenter: parent.verticalCenter
                width: 26; height: 26
                sourceSize: Qt.size(52, 52)
                asynchronous: true
                source: row.modelData.isDir ? Theme.fileIcon("folder", "")
                      : Settings.fileIcons === "system" ? Theme.icon(row.modelData.icon) + "&pack=0"
                      : Theme.fileIcon(row.modelData.icon, row.modelData.name)
            }
            Column {
                anchors { left: rowIcon.right; leftMargin: 12; right: bar.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
                spacing: 1
                Text {
                    width: parent.width
                    text: row.modelData.name
                    color: Theme.text
                    font.pixelSize: Theme.fontSize
                    elide: Text.ElideMiddle
                }
                Text {
                    width: parent.width
                    visible: root.showFiles
                    text: row.modelData.location
                    color: Theme.textFaint
                    font.pixelSize: Theme.fontSize - 2
                    elide: Text.ElideMiddle
                }
            }
            Rectangle { // quanto pesa em relação ao maior da lista
                id: bar
                anchors { right: sizeText.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                width: Math.max(60, row.width * 0.22); height: 6; radius: 3
                color: Theme.pillBg
                Rectangle {
                    width: Math.max(3, parent.width * row.modelData.size / root.largest)
                    height: parent.height; radius: 3
                    color: Theme.accent
                }
            }
            Text {
                id: sizeText
                anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                width: 70
                horizontalAlignment: Text.AlignRight
                text: Theme.sizeLabel(row.modelData.size)
                color: Theme.text
                font.pixelSize: Theme.fontSize - 1
            }
        }
    }

    Item {
        id: actions
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 14 }
        height: root.pickedList.length ? 36 : 0
        visible: height > 0
        Text {
            anchors { left: parent.left; leftMargin: 8; verticalCenter: parent.verticalCenter }
            text: (root.pickedList.length === 1 ? "1 marcado" : root.pickedList.length + " marcados") + "  ·  " + Theme.sizeLabel(root.pickedSize)
            color: Theme.text
            font.pixelSize: Theme.fontSize
        }
        Row {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 8
            DialogButton { text: "Mover para a Lixeira"; primary: true; onClicked: root.remove(false) }
            DialogButton { text: "Excluir de vez…"; primary: true; destructive: true; onClicked: root.remove(true) }
        }
    }

    GlassMenu {
        id: rowMenu
        property var item: ({})
        GlassMenuItem { text: "Mostrar na Pasta"; onTriggered: root.reveal(rowMenu.item.path) }
        GlassMenuItem { text: "Copiar Caminho"; onTriggered: root.ops.copyText(rowMenu.item.path) }
    }
}
