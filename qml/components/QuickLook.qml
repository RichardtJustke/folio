import QtQuick
import QtQuick.Controls
import QtMultimedia
import Folio

// Visualização rápida (Espaço): imagem, vídeo, áudio, código, Markdown, PDF, documentos, planilhas, fontes,
// conteúdo de pastas e compactados; o resto mostra miniatura ou ícone.
// Não rouba o foco: as setas continuam navegando na vista e o preview acompanha.
Item {
    id: root

    required property FileOps ops
    property var entry: ({})
    property bool shown: false
    property real originX: 0 // centro da miniatura de origem, relativo ao centro da janela
    property real originY: 0

    readonly property bool hasEntry: entry !== undefined && entry.path !== undefined
    readonly property bool isMedia: hasEntry && !entry.isDir && !!entry.mime
                                    && (entry.mime.startsWith("video/") || entry.mime.startsWith("audio/"))

    property int position: 0 // "3 de 42"
    property int total: 0
    property bool full: false // tela cheia (F)
    property int textSize: 13
    property bool arrowKeys: false // a lista não usa ←/→: aqui elas trocam de arquivo (a grade já anda com elas)
    signal step(int delta)
    signal openRequested
    onShownChanged: if (!shown) full = false

    readonly property string kind: !hasEntry || entry.isDir ? "" : reader.kindOf(entry.name, entry.mime || "")
    PreviewDoc {
        id: reader
        path: root.shown && root.hasEntry ? root.entry.path : ""
        kind: root.kind
    }

    // zoom da imagem (Ctrl+roda/Ctrl+= no Main, roda e pinça aqui dentro)
    function zoomBy(f) {
        const it = content.item
        if (it && it.zoomAt) it.zoomAt(f, content.width / 2, content.height / 2)
        else if (it && it.zoomBy) it.zoomBy(f)
        else textSize = Math.max(9, Math.min(32, textSize + (f > 1 ? 1 : -1)))
    }
    function resetZoom() {
        if (content.item && content.item.reset) content.item.reset()
        textSize = 13
    }

    Shortcut { sequence: "Left"; enabled: root.shown && root.arrowKeys; onActivated: root.step(-1) }
    Shortcut { sequence: "Right"; enabled: root.shown && root.arrowKeys; onActivated: root.step(1) }
    Shortcut { sequence: "F"; enabled: root.shown; onActivated: root.full = !root.full }

    Shortcut { sequences: ["+", "="]; enabled: root.shown; onActivated: root.zoomBy(1.25) }
    Shortcut { sequence: "-"; enabled: root.shown; onActivated: root.zoomBy(0.8) }
    Shortcut { sequence: "0"; enabled: root.shown; onActivated: root.resetZoom() }

    anchors.fill: parent
    visible: opacity > 0
    opacity: shown && hasEntry ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Theme.dur(160) } }

    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.35)
        MouseArea { anchors.fill: parent; onClicked: root.shown = false; onWheel: w => w.accepted = true }
    }

    Rectangle {
        id: panel
        anchors.centerIn: parent
        anchors.horizontalCenterOffset: root.shown ? 0 : root.originX
        anchors.verticalCenterOffset: root.shown ? 0 : root.originY
        Behavior on anchors.horizontalCenterOffset { NumberAnimation { duration: Theme.dur(260); easing.type: Easing.OutCubic } }
        Behavior on anchors.verticalCenterOffset { NumberAnimation { duration: Theme.dur(260); easing.type: Easing.OutCubic } }
        width: root.full ? parent.width : Math.min(parent.width * 0.86, 1180)
        height: root.full ? parent.height : Math.min(parent.height * 0.88, 900)
        radius: root.full ? 0 : 14
        color: Theme.tint(Theme.menuBg, 0.985) // quase sólido: o que está atrás não atrapalha a leitura
        border.width: 1
        border.color: Theme.borderStrong
        scale: root.shown ? 1 : (root.originX === 0 && root.originY === 0 ? 0.96 : 0.25)
        Behavior on scale { NumberAnimation { duration: Theme.dur(260); easing.type: Easing.OutCubic } }

        MouseArea { anchors.fill: parent } // não fecha ao clicar no painel

        Text {
            id: titleText
            anchors { left: navRow.right; right: openBtn.left; top: parent.top; margins: 14 }
            text: root.hasEntry ? root.entry.name : ""
            color: Theme.text
            font.pixelSize: 14
            font.weight: Font.Bold
            elide: Text.ElideMiddle
            horizontalAlignment: Text.AlignHCenter
        }

        component NavButton: Rectangle {
            property string icon
            signal clicked
            width: 24; height: 24; radius: 12
            opacity: enabled ? 1 : 0.35
            color: navArea.containsMouse ? Theme.hover : "transparent"
            Image { anchors.centerIn: parent; width: 14; height: 14; sourceSize: Qt.size(28, 28); source: Theme.icon(parent.icon, Theme.textDim) }
            MouseArea { id: navArea; anchors.fill: parent; hoverEnabled: true; onClicked: parent.clicked() }
        }
        Row { // anterior, próximo e posição
            id: navRow
            anchors { left: parent.left; top: parent.top; margins: 10 }
            spacing: 2
            NavButton { icon: "go-previous-symbolic"; enabled: root.position > 1; onClicked: root.step(-1) }
            NavButton { icon: "go-next-symbolic"; enabled: root.position < root.total; onClicked: root.step(1) }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                leftPadding: 4
                text: root.position > 0 ? root.position + " de " + root.total : ""
                color: Theme.textFaint
                font.pixelSize: 12
            }
        }
        Rectangle {
            id: openBtn
            anchors { right: closeBtn.left; rightMargin: 8; verticalCenter: closeBtn.verticalCenter }
            width: openText.implicitWidth + 20; height: 24; radius: 12
            color: openArea.containsMouse ? Theme.buttonHover : Theme.buttonBg
            Text { id: openText; anchors.centerIn: parent; text: "Abrir"; color: Theme.text; font.pixelSize: 12 }
            MouseArea { id: openArea; anchors.fill: parent; hoverEnabled: true; onClicked: root.openRequested() }
        }

        Rectangle {
            id: closeBtn
            anchors { right: parent.right; top: parent.top; margins: 10 }
            width: 24; height: 24; radius: 12
            color: closeArea.containsMouse ? Theme.hover : "transparent"
            Image {
                anchors.centerIn: parent
                width: 12; height: 12
                sourceSize: Qt.size(24, 24)
                source: Theme.icon("window-close-symbolic", Theme.textDim)
            }
            MouseArea { id: closeArea; anchors.fill: parent; hoverEnabled: true; onClicked: root.shown = false }
        }

        Loader {
            id: content
            anchors { left: parent.left; right: parent.right; top: titleText.bottom; bottom: footer.top; margins: 16 }
            active: root.hasEntry && root.visible
            sourceComponent: {
                if (!root.hasEntry) return null
                if (root.entry.isDir || root.entry.isArchive) return listingComp
                // vídeo e áudio tocam de verdade, mesmo tendo miniatura
                if (root.isMedia) return mediaComp
                if (root.kind === "pdf") return pdfComp
                if (root.kind === "font") return fontComp
                if (["code", "markdown", "text", "office", "table"].includes(root.kind)) return docComp
                switch (root.entry.preview) {
                case "image": return root.entry.mime === "image/gif" ? gifComp : imageComp
                case "text": return docComp
                case "thumb": return thumbComp
                default: return iconComp
                }
            }
        }

        Text {
            id: footer
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 14 }
            horizontalAlignment: Text.AlignHCenter
            color: Theme.textDim
            font.pixelSize: 12
            elide: Text.ElideMiddle
            text: !root.hasEntry ? ""
                : [content.item && content.item.info ? content.item.info : reader.info, root.entry.typeName,
                   root.entry.isDir ? Theme.itemsLabel(root.entry.itemCount) : Theme.sizeLabel(root.entry.size),
                   Theme.dateLabel(root.entry.modified),
                   "← → navegar", "F tela cheia", "Espaço fecha"].filter(t => t).join("  ·  ")
        }
    }

    Component {
        id: imageComp
        // imagem com zoom: roda (ou pinça no touchpad) aproxima no ponto do cursor, arrastar move,
        // duplo clique alterna entre caber na tela e 250%. Acima de 150%, carrega a resolução cheia.
        Item {
            id: viewer
            property real zoom: 1
            readonly property url src: root.ops.fileUrl(root.entry.path)
            onSrcChanged: reset()
            clip: true

            function reset() {
                zoom = 1
                flick.resizeContent(width, height, Qt.point(0, 0))
                flick.contentX = 0
                flick.contentY = 0
            }
            function zoomAt(f, px, py) {
                const z = Math.max(1, Math.min(20, zoom * f))
                if (Math.abs(z - zoom) < 0.001) return
                zoom = z
                flick.resizeContent(width * z, height * z, Qt.point(flick.contentX + px, flick.contentY + py))
                flick.returnToBounds()
            }
            onWidthChanged: if (zoom === 1) reset()
            onHeightChanged: if (zoom === 1) reset()

            Flickable {
                id: flick
                anchors.fill: parent
                contentWidth: width
                contentHeight: height
                interactive: viewer.zoom > 1
                boundsBehavior: Flickable.StopAtBounds
                Image {
                    id: base
                    width: flick.contentWidth
                    height: flick.contentHeight
                    source: viewer.src
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    autoTransform: true
                    sourceSize: Qt.size(2048, 2048)
                    smooth: true
                    mipmap: true
                    visible: !hi.visible
                }
                Image {
                    id: hi
                    anchors.fill: base
                    source: viewer.zoom > 1.5 ? viewer.src : ""
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    autoTransform: true
                    sourceSize: Qt.size(12000, 12000) // limite, não ampliação
                    smooth: true
                    mipmap: true
                    visible: status === Image.Ready
                }
            }
            WheelHandler {
                target: null
                onWheel: e => viewer.zoomAt(e.angleDelta.y > 0 ? 1.2 : 1 / 1.2, point.position.x, point.position.y)
            }
            PinchHandler {
                target: null
                property real last: 1
                onActiveChanged: last = 1
                onActiveScaleChanged: {
                    viewer.zoomAt(activeScale / last, centroid.position.x, centroid.position.y)
                    last = activeScale
                }
            }
            TapHandler {
                onDoubleTapped: e => viewer.zoom > 1 ? viewer.reset() : viewer.zoomAt(2.5, e.position.x, e.position.y)
            }

            BusyIndicator {
                anchors.centerIn: parent
                running: base.status === Image.Loading
                visible: running
            }
            // imagem que o Qt não consegue abrir (formato sem plugin, arquivo corrompido): miniatura ou ícone
            Loader {
                anchors.fill: parent
                active: base.status === Image.Error
                sourceComponent: root.entry.thumb ? thumbComp : iconComp
            }
            Rectangle { // nível de zoom
                anchors { right: parent.right; bottom: parent.bottom; margins: 6 }
                visible: viewer.zoom > 1.001
                width: zoomText.implicitWidth + 16; height: 22; radius: 11
                color: Theme.overlay(0.5)
                Text {
                    id: zoomText
                    anchors.centerIn: parent
                    text: Math.round(viewer.zoom * 100) + "%  ·  0 para caber"
                    color: Theme.text
                    font.pixelSize: 11
                }
            }
        }
    }
    Component {
        id: gifComp
        AnimatedImage {
            id: anim
            source: root.ops.fileUrl(root.entry.path)
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            Loader { // GIF que o Qt não consegue animar: cai para a imagem comum
                anchors.fill: parent
                active: anim.status === Image.Error
                sourceComponent: imageComp
            }
        }
    }
    Component {
        id: thumbComp
        Image {
            source: "image://thumb/" + root.entry.thumb
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            sourceSize: Qt.size(512, 512)
            smooth: true
        }
    }
    Component {
        id: docComp
        Item {
            TextPreview {
                anchors.fill: parent
                visible: reader.format !== ""
                doc: reader
                fileName: root.entry.name
                fontSize: root.textSize
            }
            Loader { // não deu para ler (arquivo estragado, documento vazio): miniatura ou ícone
                anchors.fill: parent
                active: !reader.loading && reader.format === ""
                sourceComponent: root.entry.thumb ? thumbComp : iconComp
            }
        }
    }
    Component {
        id: pdfComp
        Item {
            id: pdf
            readonly property string info: view.item ? view.item.info : ""
            function zoomBy(f) { if (view.item) view.item.zoomBy(f) }
            function reset() { if (view.item) view.item.reset() }
            Loader {
                id: view
                anchors.fill: parent
                source: "PdfPreview.qml"
                onLoaded: item.source = Qt.binding(() => root.ops.fileUrl(root.entry.path))
            }
            Loader {
                anchors.fill: parent
                active: view.status === Loader.Error || (view.item !== null && view.item.failed)
                sourceComponent: root.entry.thumb ? thumbComp : iconComp
            }
        }
    }
    Component {
        id: fontComp
        Item {
            FontLoader { id: font; source: root.ops.fileUrl(root.entry.path) }
            Column {
                anchors.centerIn: parent
                width: parent.width - 60
                spacing: 18
                Text { text: font.name; color: Theme.textDim; font.pixelSize: 13 }
                Repeater {
                    model: [[56, "Aa Bb Cc 123"], [28, "A raposa veloz pula sobre o cão"], [20, "ABCDEFGHIJKLMNOPQRSTUVWXYZ"],
                            [20, "abcdefghijklmnopqrstuvwxyz áãâçéêíóõú"], [20, "0123456789 !?@#$%&*()[]{}"]]
                    Text {
                        required property var modelData
                        width: parent.width
                        text: modelData[1]
                        color: Theme.text
                        font.family: font.name
                        font.pixelSize: modelData[0]
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }
    Component { // o que há dentro da pasta ou do arquivo compactado
        id: listingComp
        Item {
            id: listing
            readonly property string info: root.entry.isDir || inner.loading || inner.error ? "" : Theme.itemsLabel(inner.count)
            FileModel {
                id: inner
                columns: 1
                temporaryView: true
                Component.onCompleted: groupByDate = false
                path: root.entry.path + (root.entry.isDir ? "" : "::")
            }
            ListView {
                anchors.fill: parent
                clip: true
                model: inner.rows
                reuseItems: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: Item {
                    id: line
                    required property var items
                    required property int index
                    readonly property var file: items[0] ?? ({})
                    width: ListView.view.width
                    height: 30
                    Rectangle { anchors.fill: parent; radius: 6; color: line.index % 2 ? "transparent" : Theme.overlay(0.03) }
                    Image {
                        id: lineIcon
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: 18; height: 18
                        sourceSize: Qt.size(36, 36)
                        asynchronous: true
                        source: !line.file.name ? "" : line.file.isDir ? Theme.icon("folder-symbolic", Theme.accent)
                              : Settings.fileIcons === "system" ? Theme.icon(line.file.icon) + "&pack=0" : Theme.fileIcon(line.file.icon, line.file.name)
                    }
                    Text {
                        anchors { left: lineIcon.right; leftMargin: 10; right: lineSize.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        text: line.file.name ?? ""
                        textFormat: Text.PlainText
                        color: Theme.text
                        font.pixelSize: 13
                        elide: Text.ElideMiddle
                    }
                    Text {
                        id: lineSize
                        anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                        text: line.file.isDir ? Theme.itemsLabel(line.file.itemCount) : line.file.size > 0 ? Theme.sizeLabel(line.file.size) : ""
                        color: Theme.textFaint
                        font.pixelSize: 12
                    }
                }
            }
            Loader { // vazia ou ilegível
                anchors.fill: parent
                active: !inner.loading && inner.count === 0
                sourceComponent: iconComp
            }
            Text {
                anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 20 }
                visible: !inner.loading && inner.count === 0
                text: inner.error || (root.entry.isDir ? "Pasta vazia" : "")
                color: Theme.textFaint
                font.pixelSize: 13
            }
        }
    }
    Component {
        id: iconComp
        Item {
            FolderIcon {
                visible: root.entry.isDir
                anchors.centerIn: parent
                width: 192; height: 192
                glyph: root.entry.glyph || ""
            }
            Image {
                visible: !root.entry.isDir
                anchors.centerIn: parent
                width: 160; height: 160
                sourceSize: Qt.size(256, 256)
                source: root.entry.isDir ? ""
                      : Settings.fileIcons === "system" ? Theme.icon(root.entry.icon) + "&pack=0"
                      : Theme.fileIcon(root.entry.icon, root.entry.name)
            }
        }
    }

    // vídeo/áudio: toca sozinho; clique pausa; barra para avançar
    Component {
        id: mediaComp
        Item {
            id: media
            function timeLabel(ms) {
                const t = Math.max(0, Math.floor(ms / 1000))
                const h = Math.floor(t / 3600), m = Math.floor(t % 3600 / 60), sec = t % 60
                return (h > 0 ? h + ":" + String(m).padStart(2, "0") : m) + ":" + String(sec).padStart(2, "0")
            }

            MediaPlayer {
                id: player
                source: root.ops.fileUrl(root.entry.path)
                audioOutput: AudioOutput { id: audioOut; volume: 1.0 }
                videoOutput: videoOut
                loops: MediaPlayer.Infinite
            }
            VideoOutput {
                id: videoOut
                anchors { left: parent.left; right: parent.right; top: parent.top; bottom: bar.top; bottomMargin: 8 }
                visible: player.hasVideo
            }
            Image { // áudio, ou enquanto o vídeo não começa: miniatura ou ícone
                anchors.centerIn: videoOut
                visible: !player.hasVideo
                width: Math.min(videoOut.width, root.entry.thumb ? 256 : 128)
                height: Math.min(videoOut.height, root.entry.thumb ? 256 : 128)
                fillMode: Image.PreserveAspectFit
                sourceSize: Qt.size(256, 256)
                source: root.entry.thumb ? "image://thumb/" + root.entry.thumb : Theme.fileIcon(root.entry.icon, root.entry.name)
            }
            Text {
                anchors { horizontalCenter: videoOut.horizontalCenter; top: videoOut.verticalCenter; topMargin: 140 }
                visible: player.error !== MediaPlayer.NoError
                text: "Não foi possível reproduzir: " + player.errorString
                color: Theme.textDim
                font.pixelSize: 12
            }
            TapHandler {
                onTapped: player.playbackState === MediaPlayer.PlayingState ? player.pause() : player.play()
            }

            Row {
                id: bar
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                height: 32
                spacing: 10
                Rectangle {
                    width: 40; height: 32; radius: 16
                    color: playArea.containsMouse ? Theme.accent : Theme.overlay(0.12)
                    Image {
                        anchors.centerIn: parent
                        width: 16; height: 16
                        sourceSize: Qt.size(32, 32)
                        source: Theme.icon(player.playbackState === MediaPlayer.PlayingState ? "media-playback-pause-symbolic"
                                                                                           : "media-playback-start-symbolic", Theme.text)
                    }
                    MouseArea {
                        id: playArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: player.playbackState === MediaPlayer.PlayingState ? player.pause() : player.play()
                    }
                }
                Slider {
                    id: seek
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 40 - timeText.width - muteBtn.width - 3 * parent.spacing
                    from: 0
                    to: Math.max(1, player.duration)
                    enabled: player.seekable
                    value: pressed ? value : player.position
                    onMoved: player.position = value
                    background: Rectangle {
                        x: seek.leftPadding
                        y: seek.topPadding + seek.availableHeight / 2 - height / 2
                        width: seek.availableWidth; height: 4; radius: 2
                        color: Theme.pillBg
                        Rectangle { width: seek.visualPosition * parent.width; height: parent.height; radius: 2; color: Theme.accent }
                    }
                    handle: Rectangle {
                        x: seek.leftPadding + seek.visualPosition * (seek.availableWidth - width)
                        y: seek.topPadding + seek.availableHeight / 2 - height / 2
                        width: 12; height: 12; radius: 6
                        color: Theme.text
                        visible: seek.hovered || seek.pressed
                    }
                }
                Text {
                    id: timeText
                    anchors.verticalCenter: parent.verticalCenter
                    text: media.timeLabel(player.position) + " / " + media.timeLabel(player.duration)
                    color: Theme.textDim
                    font.pixelSize: 11
                    font.family: "monospace"
                }
                Rectangle {
                    id: muteBtn
                    width: 32; height: 32; radius: 16
                    color: muteArea.containsMouse ? Theme.hover : "transparent"
                    Image {
                        anchors.centerIn: parent
                        width: 16; height: 16
                        sourceSize: Qt.size(32, 32)
                        source: Theme.icon(audioOut.muted ? "audio-volume-muted-symbolic" : "audio-volume-high-symbolic", Theme.textDim)
                    }
                    MouseArea { id: muteArea; anchors.fill: parent; hoverEnabled: true; onClicked: audioOut.muted = !audioOut.muted }
                }
            }

            Component.onCompleted: player.play()
        }
    }
}
