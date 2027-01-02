import QtQuick
import Folio

// Mouse, arrastar (DnD nativo, funciona entre apps) e soltar — usado por tiles e linhas.
Item {
    id: root

    required property var entry
    required property var view // FileGrid
    property bool active: true

    readonly property bool hovered: mouse.containsMouse
    readonly property bool dropHover: drop.containsDrag
    readonly property bool dragging: mouse.drag.active // o item arrastado fica esmaecido

    anchors.fill: parent

    // ── efeitos no item (o pai: FileTile / FileListRow) ──
    property real slideX: 0
    property real slideY: 0
    property real shakeX: 0
    Translate { id: fxShift; x: root.slideX + root.shakeX; y: root.slideY }

    // as animações só existem nos itens que precisaram de uma (montar todas pesava na rolagem)
    property var fx: null
    function effects() {
        if (!fx) fx = fxComp.createObject(root)
        return fx
    }

    // vizinhos deslizam para o novo lugar quando algo some ou muda de ordem
    function slideFrom(dx, dy) {
        if (!Theme.motion) return
        slideX = dx
        slideY = dy
        effects().slide.restart()
    }

    // item novo (criado, extraído, colado): cresce com leve "mola", em cascata
    function pop(order) {
        if (!Theme.motion || !parent) return
        effects().popDelay = Math.min(order, 8) * 60
        effects().pop.restart()
    }

    function shake() {
        if (Theme.motion) effects().shake.restart()
    }

    // o item vai mostrar outro arquivo: nada da animação anterior pode sobrar
    function resetEffects() {
        if (fx) { fx.slide.stop(); fx.pop.stop(); fx.shake.stop() }
        slideX = 0
        slideY = 0
        shakeX = 0
        if (parent) { parent.scale = 1; parent.opacity = 1 }
    }

    Component {
        id: fxComp
        QtObject {
            id: anims
            property int popDelay: 0
            readonly property ParallelAnimation slide: ParallelAnimation {
                NumberAnimation { target: root; property: "slideX"; to: 0; duration: Theme.dur(320); easing.type: Easing.OutCubic }
                NumberAnimation { target: root; property: "slideY"; to: 0; duration: Theme.dur(320); easing.type: Easing.OutCubic }
            }
            readonly property SequentialAnimation pop: SequentialAnimation {
                ScriptAction { script: { root.parent.scale = 0.6; root.parent.opacity = 0 } }
                PauseAnimation { duration: Theme.dur(anims.popDelay) }
                ParallelAnimation {
                    NumberAnimation { target: root.parent; property: "opacity"; to: 1; duration: Theme.dur(160) }
                    SequentialAnimation {
                        NumberAnimation { target: root.parent; property: "scale"; to: 1.06; duration: Theme.dur(230); easing.type: Easing.OutCubic }
                        NumberAnimation { target: root.parent; property: "scale"; to: 1; duration: Theme.dur(150); easing.type: Easing.InOutQuad }
                    }
                }
            }
            readonly property SequentialAnimation shake: SequentialAnimation {
                NumberAnimation { target: root; property: "shakeX"; to: -7; duration: Theme.dur(60) }
                NumberAnimation { target: root; property: "shakeX"; to: 7; duration: Theme.dur(90) }
                NumberAnimation { target: root; property: "shakeX"; to: -4; duration: Theme.dur(80) }
                NumberAnimation { target: root; property: "shakeX"; to: 0; duration: Theme.dur(60) }
            }
        }
    }

    // ── registro na vista: a lista recicla os itens, então o mesmo item passa por vários arquivos ──
    property bool live: true // false enquanto a linha está guardada para reuso
    readonly property string key: live ? entry.path : ""
    property string shownPath: "" // arquivo registrado agora
    property var home: null       // última posição assentada, em coordenadas da lista
    property bool ready: false
    onKeyChanged: if (ready) rebind()
    function rebind() {
        if (key === shownPath) return
        if (shownPath) { view.unregisterTile(root); resetEffects() }
        shownPath = key
        home = null
        if (shownPath) view.registerTile(root)
    }
    Component.onCompleted: {
        parent.transform = fxShift
        ready = true
        rebind()
    }
    Component.onDestruction: if (view && shownPath) view.unregisterTile(root)

    MouseArea {
        id: mouse

        property bool collapseOnRelease: false

        anchors.fill: parent
        enabled: root.active
        hoverEnabled: true
        preventStealing: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        drag.target: proxy
        drag.threshold: 8

        onPressed: e => {
            root.view.forceActiveFocus()
            collapseOnRelease = false
            const fm = root.view.fileModel
            const selected = fm.isSelected(root.entry.index)
            if (e.button === Qt.MiddleButton)
                return
            if (e.button === Qt.RightButton) {
                if (!selected) fm.select(root.entry.index, 0)
                root.view.openItemMenu()
                return
            }
            // item já selecionado: mantém a seleção para permitir arrastar vários
            if (selected && !(e.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) {
                collapseOnRelease = true
                fm.currentIndex = root.entry.index
                return
            }
            fm.select(root.entry.index, e.modifiers)
        }
        onReleased: {
            if (collapseOnRelease) root.view.fileModel.select(root.entry.index, 0)
            collapseOnRelease = false
        }
        onClicked: e => {
            if (e.button === Qt.MiddleButton && root.entry.isDir) root.view.openInNewTab(root.entry.path)
            else if (e.button === Qt.LeftButton && Settings.singleClick && !(e.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)))
                root.view.activate(root.entry)
        }
        onDoubleClicked: e => { if (e.button === Qt.LeftButton) root.view.activate(root.entry) }
    }

    Item {
        id: proxy
        width: 1; height: 1
        Drag.dragType: Drag.Automatic
        Drag.supportedActions: Qt.CopyAction | Qt.MoveAction
        Drag.proposedAction: Qt.MoveAction
        Drag.onDragFinished: root.resetDrag()
    }

    // o arraste nativo (Drag.Automatic) roda num laço próprio: o MouseArea não recebe o "soltar"
    // e ficaria preso em pressed/drag.active, com o item esmaecido. Desligar e religar zera tudo.
    function resetDrag() {
        proxy.Drag.active = false
        proxy.x = 0
        proxy.y = 0
        mouse.enabled = false
        mouse.enabled = Qt.binding(() => root.active)
    }

    Connections {
        target: mouse.drag
        function onActiveChanged() {
            if (!mouse.drag.active) { if (!proxy.Drag.active) { proxy.x = 0; proxy.y = 0 } return }
            mouse.collapseOnRelease = false
            const paths = root.view.fileModel.selectedPaths()
            proxy.Drag.mimeData = { "text/uri-list": root.view.ops.uriList(paths) }
            proxy.Drag.hotSpot = Qt.point(62, 64) // cursor no meio do ícone da frente
            root.view.dragImage(root.entry, url => {
                if (!mouse.drag.active) return // soltou antes da captura ficar pronta
                proxy.Drag.imageSource = url
                proxy.Drag.active = true
            })
        }
    }

    DropArea {
        id: drop
        anchors.fill: parent
        enabled: root.entry.isDir
        onDropped: d => root.view.handleDrop(d, root.entry.path, root)
    }
}
