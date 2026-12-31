import QtQuick
import QtQuick.Controls
import Folio

// Adicionar/editar um servidor SSH salvo. Ele passa a aparecer em "Servidores" na barra lateral e em
// Discos, no Início; o clique conecta pelo sshfs com a chave escolhida.
GlassPopup {
    id: root

    required property Servers servers
    required property FileOps ops
    property string editing: "" // nome do servidor em edição ("" = novo)
    property var keys: []
    property var hosts: []

    signal quickConnect

    width: Math.min(480, Overlay.overlay ? Overlay.overlay.width - 40 : 480)
    closePolicy: servers.busy ? Popup.NoAutoClose : Popup.CloseOnEscape

    function show(name) {
        editing = name || ""
        keys = servers.sshKeys()
        hosts = ops.sshHosts()
        const s = editing ? servers.server(editing) : ({})
        nameField.text = s.name || ""
        hostField.text = s.host ? (s.user ? s.user + "@" : "") + s.host : ""
        portField.text = s.port && s.port !== 22 ? String(s.port) : ""
        keyField.text = s.key !== undefined ? s.key : (keys.length === 1 ? keys[0] : "")
        pathField.text = s.path || ""
        open()
        (editing ? hostField : nameField).forceActiveFocus()
    }
    function submit() {
        if (servers.busy) return
        const ok = servers.save({ name: nameField.text, host: hostField.text, port: parseInt(portField.text) || 22,
                                  key: keyField.text, path: pathField.text }, editing)
        if (ok) servers.mount(nameField.text.trim())
    }

    component Label: Text {
        color: Theme.textDim
        font.pixelSize: 11
        font.weight: Font.DemiBold
    }
    component Field: TextField {
        id: f
        width: parent.width
        enabled: !root.servers.busy
        placeholderTextColor: Theme.textFaint
        color: Theme.text
        font.pixelSize: 13
        selectionColor: Theme.accent
        leftPadding: 10
        background: Rectangle { radius: 8; color: Theme.pillBg; border.width: 1; border.color: f.activeFocus ? Theme.accent : Theme.border }
        onAccepted: root.submit()
    }
    component Chip: Rectangle {
        id: chip
        property string label
        property bool on: false
        signal clicked
        width: chipText.implicitWidth + 20; height: 26; radius: 13
        color: on ? Theme.accent : chipArea.containsMouse ? Theme.hover : Theme.pillBg
        border.width: on ? 0 : 1
        border.color: Theme.border
        Text { id: chipText; anchors.centerIn: parent; text: chip.label; color: chip.on ? Theme.accentText : Theme.text; font.pixelSize: 11 }
        MouseArea { id: chipArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: chip.clicked() }
    }

    contentItem: Column {
        spacing: 10

        Row {
            spacing: 10
            Image {
                anchors.verticalCenter: parent.verticalCenter
                width: 22; height: 22
                sourceSize: Qt.size(44, 44)
                source: Theme.icon("network-server-symbolic,folder-remote-symbolic", Theme.accent)
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: root.editing ? "Editar servidor" : "Adicionar servidor"
                color: Theme.text
                font.pixelSize: 15
                font.weight: Font.Bold
            }
        }
        Text {
            width: parent.width
            visible: !root.servers.available
            text: "Falta o sshfs para abrir servidores como discos. Instale com: sudo pacman -S sshfs"
            color: Theme.danger
            font.pixelSize: 11
            wrapMode: Text.Wrap
        }

        Label { text: "Nome" }
        Field { id: nameField; placeholderText: "Ex.: Cliente Acme (produção)" }

        Row {
            width: parent.width
            spacing: 8
            Column {
                width: parent.width - 98
                spacing: 4
                Label { text: "Endereço" }
                Field { id: hostField; placeholderText: "usuario@servidor.com ou 203.0.113.10" }
            }
            Column {
                width: 90
                spacing: 4
                Label { text: "Porta" }
                Field { id: portField; placeholderText: "22"; validator: IntValidator { bottom: 1; top: 65535 } }
            }
        }
        Flow { // hosts do ~/.ssh/config viram atalho
            visible: root.hosts.length > 0 && !root.editing
            width: parent.width
            spacing: 6
            Repeater {
                model: root.hosts
                delegate: Chip {
                    required property string modelData
                    label: modelData
                    on: hostField.text === modelData
                    onClicked: { hostField.text = modelData; if (!nameField.text) nameField.text = modelData }
                }
            }
        }

        Label { text: "Chave SSH" }
        Field { id: keyField; placeholderText: "~/.ssh/id_ed25519 (vazio = ssh-agent / ~/.ssh/config)" }
        Flow {
            visible: root.keys.length > 0
            width: parent.width
            spacing: 6
            Repeater {
                model: root.keys
                delegate: Chip {
                    required property string modelData
                    label: modelData.replace(/^~\/\.ssh\//, "")
                    on: keyField.text === modelData
                    onClicked: keyField.text = on ? "" : modelData
                }
            }
        }

        Label { text: "Pasta inicial" }
        Field { id: pathField; placeholderText: "Vazio = pasta do usuário  ·  ex.: /var/www" }

        Text {
            width: parent.width
            text: root.servers.busy ? root.servers.busyLabel + "…"
                : "Chaves com senha precisam estar carregadas no ssh-agent (ssh-add). Na primeira conexão, a identidade do servidor é salva no known_hosts."
            color: root.servers.busy ? Theme.accent : Theme.textFaint
            font.pixelSize: 11
            wrapMode: Text.Wrap
        }

        Item {
            width: parent.width
            height: 30
            Text {
                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                visible: !root.servers.busy && !root.editing
                text: "Conexão rápida, sem salvar…"
                color: Theme.accent
                font.pixelSize: 12
                font.underline: quickArea.containsMouse
                MouseArea {
                    id: quickArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: { root.close(); root.quickConnect() }
                }
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                DialogButton { text: root.servers.busy ? "Cancelar" : "Fechar"; onClicked: root.servers.busy ? root.servers.cancel() : root.close() }
                DialogButton {
                    visible: !root.servers.busy
                    text: root.editing ? "Salvar e conectar" : "Adicionar e conectar"
                    primary: true
                    onClicked: root.submit()
                }
            }
        }
    }
}
