import QtQuick
import QtQuick.Controls
import Folio

// Busca rápida (Ctrl+P): digite parte do nome; ↑/↓ escolhem; Enter abre (pasta: navega);
// Shift+Enter mostra o item na pasta; os filtros valem junto com o texto. Sem nada: arquivos recentes.
Popup {
    id: root

    required property FileOps ops
    signal navigate(string path)
    signal reveal(string path)

    property int current: 0
    property string kind: ""
    property real minSize: 0
    property int days: 0
    readonly property bool filtered: kind !== "" || minSize > 0 || days > 0
    onKindChanged: Qt.callLater(refresh) // depois que "filtered" acompanhar
    onMinSizeChanged: Qt.callLater(refresh)
    onDaysChanged: Qt.callLater(refresh)
    function refresh() {
        if (opened) finder.search(field.text, filtered ? { kind: kind, minSize: minSize, days: days } : {})
    }

    function show() {
        field.text = ""
        kind = ""
        minSize = 0
        days = 0
        current = 0
        finder.prepare()
        finder.search("")
        open()
        field.forceActiveFocus()
    }

    function activate(i, inFolder) {
        const r = finder.results[i]
        if (!r) return
        close()
        if (r.isDir && !inFolder) root.navigate(r.path)
        else if (inFolder) root.reveal(r.path)
        else root.ops.open(r.path)
    }

    parent: Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: Math.round(parent.height * 0.14)
    width: Math.min(700, parent.width - 40)
    padding: 8
    modal: true
    dim: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onClosed: finder.cancel()

    QuickFind {
        id: finder
        onResultsChanged: root.current = 0
    }
    Timer { id: debounce; interval: 60; onTriggered: root.refresh() }

    background: Rectangle {
        radius: 14
        color: Theme.light ? Qt.rgba(0.98, 0.98, 0.99, 0.97) : Qt.rgba(0.16, 0.16, 0.17, 0.96)
        border.width: 1
        border.color: Theme.borderStrong
    }
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.3) }

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.dur(140); easing.type: Easing.OutQuad }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Theme.dur(140); easing.type: Easing.OutQuad }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Theme.dur(100) } }

    contentItem: Column {
        spacing: 6

        TextField {
            id: field
            width: parent.width
            height: 40
            placeholderText: "Buscar arquivos e pastas…"
            placeholderTextColor: Theme.textFaint
            color: Theme.text
            font.pixelSize: Theme.fontSize + 2
            selectionColor: Theme.accent
            leftPadding: 40
            background: Rectangle {
                radius: 10
                color: Theme.pillBg
                Image {
                    anchors { left: parent.left; leftMargin: 14; verticalCenter: parent.verticalCenter }
                    width: 16; height: 16
                    sourceSize: Qt.size(32, 32)
                    source: Theme.icon("system-search-symbolic", Theme.textDim)
                }
            }
            onTextEdited: debounce.restart()
            Keys.onDownPressed: root.current = Math.min(root.current + 1, finder.results.length - 1)
            Keys.onUpPressed: root.current = Math.max(root.current - 1, 0)
            Keys.onReturnPressed: e => root.activate(root.current, e.modifiers & Qt.ShiftModifier)
            Keys.onEnterPressed: e => root.activate(root.current, e.modifiers & Qt.ShiftModifier)
        }

        component Chip: Rectangle {
            id: chip
            property string label
            property bool on
            signal clicked
            width: chipText.implicitWidth + 20; height: 26; radius: 13
            color: on ? Theme.accent : chipArea.containsMouse ? Theme.hover : Theme.overlay(0.06)
            Text {
                id: chipText
                anchors.centerIn: parent
                text: chip.label
                color: chip.on ? Theme.accentText : Theme.textDim
                font.pixelSize: 12
            }
            MouseArea { id: chipArea; anchors.fill: parent; hoverEnabled: true; onClicked: chip.clicked() }
        }
        Flow { // filtros: tipo; tamanho e data trocam a cada clique
            width: parent.width
            leftPadding: 4
            spacing: 6
            Repeater {
                model: [["dir", "Pastas"], ["image", "Imagens"], ["video", "Vídeos"], ["audio", "Áudio"],
                        ["doc", "Documentos"], ["code", "Código"], ["archive", "Compactados"]]
                Chip {
                    required property var modelData
                    label: modelData[1]
                    on: root.kind === modelData[0]
                    onClicked: root.kind = on ? "" : modelData[0]
                }
            }
            Chip {
                readonly property var steps: [0, 10e6, 100e6, 1e9]
                label: root.minSize > 0 ? "Mais de " + Theme.sizeLabel(root.minSize) : "Tamanho"
                on: root.minSize > 0
                onClicked: root.minSize = steps[(steps.indexOf(root.minSize) + 1) % steps.length]
            }
            Chip {
                readonly property var steps: [0, 1, 7, 30, 365]
                label: ["Data", "Último dia", "Última semana", "Último mês", "Último ano"][steps.indexOf(root.days)]
                on: root.days > 0
                onClicked: root.days = steps[(steps.indexOf(root.days) + 1) % steps.length]
            }
        }

        Text {
            visible: !finder.searching && finder.results.length === 0
            width: parent.width
            topPadding: 10; bottomPadding: 10
            horizontalAlignment: Text.AlignHCenter
            text: field.text.trim() || root.filtered ? "Nada encontrado" : "Nenhum arquivo recente"
            color: Theme.textFaint
            font.pixelSize: 12
        }

        Text {
            visible: finder.results.length > 0 && field.text.trim() === "" && !root.filtered
            leftPadding: 8
            text: "Recentes"
            color: Theme.textFaint
            font.pixelSize: 11
            font.weight: Font.DemiBold
        }

        ListView {
            id: list
            width: parent.width
            height: Math.min(contentHeight, 360)
            clip: true
            model: finder.results
            currentIndex: root.current
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 0
            delegate: Rectangle {
                id: row
                required property var modelData
                required property int index
                width: ListView.view.width
                height: 40
                radius: 8
                color: index === root.current ? Theme.selected : rowArea.containsMouse ? Theme.hover : "transparent"

                Item {
                    id: ic
                    anchors { left: parent.left; leftMargin: 10; verticalCenter: parent.verticalCenter }
                    width: 24; height: 24
                    FolderIcon { visible: row.modelData.isDir; anchors.fill: parent }
                    Image {
                        visible: !row.modelData.isDir
                        anchors.fill: parent
                        sourceSize: Qt.size(48, 48)
                        asynchronous: true
                        source: row.modelData.isDir ? ""
                              : Settings.fileIcons === "system" ? Theme.icon(row.modelData.icon) + "&pack=0"
                              : Theme.fileIcon(row.modelData.icon, row.modelData.name)
                    }
                }
                Column {
                    anchors { left: ic.right; leftMargin: 10; right: details.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                    Text { // trecho achado em destaque
                        width: parent.width
                        text: row.modelData.rich ? row.modelData.rich.replace(/<b>/g, "<b><font color='" + Theme.accent + "'>").replace(/<\/b>/g, "</font></b>")
                                                 : row.modelData.name
                        textFormat: row.modelData.rich ? Text.StyledText : Text.PlainText
                        color: Theme.text
                        font.pixelSize: Theme.fontSize
                        elide: row.modelData.rich ? Text.ElideRight : Text.ElideMiddle
                    }
                    Text {
                        width: parent.width
                        text: row.modelData.location
                        color: Theme.textFaint
                        font.pixelSize: 11
                        elide: Text.ElideLeft
                    }
                }
                Column {
                    id: details
                    anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                    visible: row.modelData.modified !== undefined
                    width: visible ? 110 : 0
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignRight
                        text: row.modelData.isDir ? "Pasta" : Theme.sizeLabel(row.modelData.size ?? 0)
                        color: Theme.textDim
                        font.pixelSize: 11
                    }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignRight
                        text: row.modelData.modified ? Theme.dateLabel(row.modelData.modified) : ""
                        color: Theme.textFaint
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                }
                MouseArea {
                    id: rowArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: e => root.activate(row.index, e.modifiers & Qt.ShiftModifier)
                }
            }
        }

        Text {
            width: parent.width
            rightPadding: 6
            horizontalAlignment: Text.AlignRight
            text: finder.searching ? "Procurando…"
                : (finder.total > finder.results.length ? finder.results.length + " de " + finder.total.toLocaleString(Qt.locale("pt_BR"), "f", 0) + " · " : "") + "Enter abre · Shift+Enter mostra na pasta"
            color: Theme.textFaint
            font.pixelSize: 11
        }
    }
}
