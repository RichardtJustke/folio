import QtQuick
import QtQuick.Controls
import Folio

// Operações em andamento: a atual (pausar, cancelar, velocidade e tempo que falta) e a fila.
Popup {
    id: root

    required property FileOps ops

    width: 320
    padding: 14
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle { radius: 12; color: Theme.menuBg; border.width: 1; border.color: Theme.borderStrong }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.dur(140) } }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Theme.dur(100) } }

    // terminou tudo: some sozinho
    Connections {
        target: root.ops
        function onBusyChanged() { if (!root.ops.busy && root.ops.queue.length === 0) root.close() }
    }

    function timeLabel(s) {
        if (s < 60) return "falta menos de 1 min"
        if (s < 3600) return "faltam " + Math.round(s / 60) + " min"
        return "faltam " + Math.floor(s / 3600) + " h " + Math.round(s % 3600 / 60) + " min"
    }

    component RoundButton: Rectangle {
        property string icon
        property string tip
        signal clicked
        width: 26; height: 26; radius: 13
        color: rbArea.containsMouse ? Theme.hover : "transparent"
        Image { anchors.centerIn: parent; width: 14; height: 14; sourceSize: Qt.size(28, 28); source: Theme.icon(parent.icon, Theme.text) }
        MouseArea { id: rbArea; anchors.fill: parent; hoverEnabled: true; onClicked: parent.clicked() }
        ToolTip.visible: rbArea.containsMouse
        ToolTip.delay: 400
        ToolTip.text: tip
    }

    contentItem: Column {
        spacing: 10

        Item {
            width: parent.width
            height: nowText.height
            Column {
                id: nowText
                width: parent.width - buttons.width - 8
                spacing: 2
                Text {
                    width: parent.width
                    text: root.ops.paused ? root.ops.busyLabel + " (em pausa)" : root.ops.busyLabel
                    color: Theme.text
                    font.pixelSize: Theme.fontSize
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Text {
                    visible: text !== ""
                    width: parent.width
                    text: root.ops.busyDetail
                    textFormat: Text.PlainText
                    color: Theme.textDim
                    font.pixelSize: 11
                    elide: Text.ElideMiddle
                }
            }
            Row {
                id: buttons
                visible: root.ops.canPause
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                RoundButton {
                    icon: root.ops.paused ? "media-playback-start-symbolic" : "media-playback-pause-symbolic"
                    tip: root.ops.paused ? "Continuar" : "Pausar"
                    onClicked: root.ops.togglePause()
                }
                RoundButton { icon: "process-stop-symbolic"; tip: "Cancelar"; onClicked: root.ops.cancel() }
            }
        }

        Column {
            width: parent.width
            spacing: 5
            visible: root.ops.canPause
            Rectangle {
                width: parent.width; height: 5; radius: 3
                color: Theme.pillBg
                Rectangle {
                    width: parent.width * root.ops.progress; height: parent.height; radius: 3
                    color: root.ops.paused ? Theme.textFaint : Theme.accent
                    Behavior on width { NumberAnimation { duration: 120 } }
                }
            }
            Text {
                width: parent.width
                elide: Text.ElideRight
                color: Theme.textFaint
                font.pixelSize: 11
                text: {
                    const parts = [Math.floor(root.ops.progress * 100) + "%"]
                    if (!root.ops.paused && root.ops.bytesPerSec > 0) parts.push(Theme.sizeLabel(root.ops.bytesPerSec) + "/s")
                    if (!root.ops.paused && root.ops.etaSeconds >= 0) parts.push(root.timeLabel(root.ops.etaSeconds))
                    return parts.join("  ·  ")
                }
            }
        }

        Rectangle { visible: root.ops.queue.length > 0; width: parent.width; height: 1; color: Theme.border }
        Text {
            visible: root.ops.queue.length > 0
            text: "Na fila"
            color: Theme.textFaint
            font.pixelSize: 11
            font.weight: Font.DemiBold
        }
        ListView {
            width: parent.width
            height: Math.min(contentHeight, 200)
            clip: true
            model: root.ops.queue
            delegate: Item {
                id: waiting
                required property var modelData
                required property int index
                width: ListView.view.width
                height: 32
                Text {
                    anchors { left: parent.left; right: drop.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    text: waiting.modelData.label + (waiting.modelData.detail ? ": " + waiting.modelData.detail : "")
                    textFormat: Text.PlainText
                    color: Theme.textDim
                    font.pixelSize: 12
                    elide: Text.ElideMiddle
                }
                RoundButton {
                    id: drop
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    icon: "window-close-symbolic"
                    tip: "Tirar da fila"
                    onClicked: root.ops.removeQueued(waiting.index)
                }
            }
        }
    }
}
