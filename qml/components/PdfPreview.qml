import QtQuick
import QtQuick.Pdf
import Folio

// PDF com todas as páginas, rolagem e seleção de texto. Carregado por nome (Loader.source): sem o
// módulo Qt PDF no sistema, só esta prévia deixa de abrir e fica a miniatura no lugar.
Item {
    id: root
    property url source
    property string info: doc.status === PdfDocument.Ready
                          ? "Página " + (view.currentPage + 1) + " de " + doc.pageCount : ""
    readonly property bool failed: doc.status === PdfDocument.Error
    function zoomBy(f) { view.renderScale = Math.max(0.2, Math.min(5, view.renderScale * f)) }
    function reset() { fit.restart() }

    PdfDocument {
        id: doc
        source: root.source
        onStatusChanged: if (doc.status === PdfDocument.Ready) fit.restart()
    }
    Timer { id: fit; interval: 30; onTriggered: if (root.width > 50) view.scaleToWidth(root.width - 24, root.height) }
    PdfMultiPageView {
        id: view
        anchors.fill: parent
        clip: true
        document: doc
    }
    onWidthChanged: fit.restart()
}
