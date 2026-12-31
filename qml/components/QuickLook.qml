import QtQuick
import QtQuick.Controls
import QtMultimedia
import Folio

// Visualização rápida (Espaço): imagem, texto, miniatura ou ícone + metadados.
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

    // zoom da imagem (Ctrl+roda/Ctrl+= no Main, roda e pinça aqui dentro)
    function zoomBy(f) { if (content.item && content.item.zoomAt) content.item.zoomAt(f, content.width / 2, content.height / 2) }
    function resetZoom() { if (content.item && content.item.reset) content.item.reset() }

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
        width: Math.min(parent.width * 0.75, 960)
        height: Math.min(parent.height * 0.82, 720)
        radius: 14
        color: Theme.menuBg
        border.width: 1
        border.color: Theme.borderStrong
        scale: root.shown ? 1 : (root.originX === 0 && root.originY === 0 ? 0.96 : 0.25)
        Behavior on scale { NumberAnimation { duration: Theme.dur(260); easing.type: Easing.OutCubic } }

        MouseArea { anchors.fill: parent } // não fecha ao clicar no painel

        Text {
            id: titleText
            anchors { left: parent.left; right: closeBtn.left; top: parent.top; margins: 14 }
            text: root.hasEntry ? root.entry.name : ""
            color: Theme.text
            font.pixelSize: 14
            font.weight: Font.Bold
            elide: Text.ElideMiddle
            horizontalAlignment: Text.AlignHCenter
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
                if (root.entry.isDir) return iconComp
                // vídeo e áudio tocam de verdade, mesmo tendo miniatura
                if (root.isMedia) return mediaComp
                switch (root.entry.preview) {
                case "image": return root.entry.mime === "image/gif" ? gifComp : imageComp
                case "text": return textComp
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
                : [root.entry.typeName,
                   root.entry.isDir ? Theme.itemsLabel(root.entry.itemCount) : Theme.sizeLabel(root.entry.size),
                   "Modificado: " + Theme.dateLabel(root.entry.modified)].join("  ·  ")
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
            sourceSize: Qt.size(256, 256)
            smooth: true
        }
    }
    Component {
        id: textComp
        ScrollView {
            clip: true
            TextArea {
                readOnly: true
                text: root.ops.readText(root.entry.path)
                color: Theme.text
                font.family: "monospace"
                font.pixelSize: 12
                wrapMode: TextEdit.NoWrap
                selectByMouse: true
                selectionColor: Theme.accent
                background: Rectangle { radius: 8; color: Qt.rgba(0, 0, 0, 0.25) }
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
