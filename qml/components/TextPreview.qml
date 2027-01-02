import QtQuick
import QtQuick.Controls
import Folio

// Texto de um arquivo na prévia: código colorido, Markdown, documentos e tabelas. Dá para selecionar e copiar.
ScrollView {
    id: root

    required property PreviewDoc doc
    required property string fileName
    property int fontSize: 13
    readonly property bool rich: doc.format === "html" || doc.format === "markdown"
    readonly property bool sheet: doc.kind === "table"

    clip: true
    background: Rectangle { radius: 8; color: root.rich ? Theme.overlay(0.05) : Qt.rgba(0, 0, 0, Theme.light ? 0.04 : 0.25) }

    TextArea {
        id: area
        readOnly: true
        selectByMouse: true
        persistentSelection: true
        padding: root.rich ? 18 : 12
        // largura de leitura confortável no meio; código e planilha rolam para o lado
        leftPadding: root.rich && !root.sheet ? Math.max(18, (root.width - 760) / 2) : padding
        rightPadding: leftPadding
        wrapMode: root.rich && !root.sheet ? TextEdit.Wrap : TextEdit.NoWrap
        textFormat: root.doc.format === "markdown" ? TextEdit.MarkdownText : root.doc.format === "html" ? TextEdit.RichText : TextEdit.PlainText
        text: root.doc.text
        color: Theme.text
        font.family: root.rich ? Qt.application.font.family : "monospace"
        font.pixelSize: root.fontSize
        selectionColor: Theme.accent
        background: null
        onLinkActivated: link => { if (/^(https?|mailto):/.test(link)) Qt.openUrlExternally(link) }
        HoverHandler { enabled: area.hoveredLink !== ""; cursorShape: Qt.PointingHandCursor }
        CodeHighlighter {
            document: area.textDocument
            fileName: root.fileName
            dark: !Theme.light
            enabled: root.doc.format === "code"
        }
    }
}
