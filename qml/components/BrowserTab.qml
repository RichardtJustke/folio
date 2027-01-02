import QtQuick
import Folio

// Uma aba: histórico + modelo + vista.
Item {
    id: root

    required property int index
    required property string startPath
    required property string revealPath // item a selecionar ao abrir
    required property FileOps ops
    required property PlacesModel places

    property alias navigator: nav
    property alias fileModel: fm
    property alias view: grid
    property alias git: git

    signal openInNewTab(string path)
    signal titleUpdated(int index, string title)
    signal requestDelete(var paths, bool permanent)
    signal requestEmptyTrash
    signal quickLook
    signal showProperties(var paths)
    signal openWith(var paths)
    signal transferTo(var paths, bool move)
    signal addToShelf(var paths)
    signal flyInto(var items, real x, real y, var target)
    signal renameMany(var paths)
    signal promptSelectPattern
    signal extractTo(var paths)
    signal purge(var paths)
    signal focusRequested(int index)
    signal openPlace(string path) // pendrive não montado / servidor desconectado: Main monta e abre

    function activate(entry) {
        if (entry.isDir) nav.go(entry.path)
        else if (entry.isArchive) fm.path = entry.path + "::"
        else ops.open(entry.path)
    }

    function newFolder() {
        const p = ops.createFolder(fm.path)
        if (!p) return
        fm.selectPath(p)
        fm.renamingPath = p
    }

    function newFile() {
        const p = ops.createFile(fm.path)
        if (!p) return
        fm.selectPath(p)
        fm.renamingPath = p
    }

    function reveal(path) {
        fm.searchQuery = ""
        const dir = ops.parentDir(path)
        if (dir !== fm.path) nav.go(dir)
        fm.selectPath(path)
    }

    Navigator { id: nav }

    // repositório Git da pasta (branch e estado dos arquivos); relê quando a listagem muda
    GitRepo {
        id: git
        path: fm.path
        enabled: Settings.gitIntegration
    }
    Timer { id: gitRefresh; interval: 400; onTriggered: git.refresh() }
    Connections {
        target: fm
        function onReloaded() { if (git.active) gitRefresh.restart() }
    }

    FileModel {
        id: fm
        columns: grid.columns
        folderViews: Settings.folderViews
        onPathChanged: root.titleUpdated(root.index, title)
    }

    Connections {
        target: nav
        function onCurrentPathChanged() {
            fm.path = nav.currentPath
            fm.selectPath(nav.lastLeft) // re-seleciona a pasta de onde viemos
        }
    }

    Component.onCompleted: {
        nav.reset(startPath)
        if (revealPath) fm.selectPath(revealPath)
    }
    onIndexChanged: titleUpdated(index, fm.title)

    readonly property bool home: fm.path === "folio:home"
    readonly property bool cleanup: fm.path === "folio:cleanup"

    // qualquer clique no painel o torna o ativo, mesmo nas páginas sem lista de arquivos
    PointHandler { onActiveChanged: if (active) root.focusRequested(root.index) }

    Loader {
        anchors.fill: parent
        active: root.cleanup
        sourceComponent: CleanupPage {
            ops: root.ops
            onReveal: path => root.reveal(path)
            onRequestTrash: paths => root.requestDelete(paths, false)
            onRequestPurge: paths => root.purge(paths)
            onRequestEmptyTrash: root.requestEmptyTrash()
        }
    }

    HomePage {
        anchors.fill: parent
        visible: root.home
        places: root.places
        ops: root.ops
        onNavigate: path => path.startsWith("folio:mount:") || path.startsWith("folio:server:") ? root.openPlace(path) : nav.go(path)
        onReveal: path => root.reveal(path)
    }

    FileGrid {
        id: grid
        anchors.fill: parent
        visible: !root.home && !root.cleanup
        fileModel: fm
        git: git
        ops: root.ops
        places: root.places
        focus: true
        onActivate: entry => root.activate(entry)
        onNewFolder: root.newFolder()
        onNewFile: root.newFile()
        onShowProperties: paths => root.showProperties(paths)
        onOpenWith: paths => root.openWith(paths)
        onTransferTo: (paths, move) => root.transferTo(paths, move)
        onAddToShelf: paths => root.addToShelf(paths)
        onFlyInto: (items, x, y, target) => root.flyInto(items, x, y, target)
        onRenameMany: paths => root.renameMany(paths)
        onPromptSelectPattern: root.promptSelectPattern()
        onOpenTerminalHere: dir => root.ops.openTerminal(dir)
        onEnterArchive: path => fm.path = path + "::"
        onOpenInNewTab: path => root.openInNewTab(path)
        onRevealInFolder: path => root.reveal(path)
        onRequestDelete: (paths, permanent) => root.requestDelete(paths, permanent)
        onRequestEmptyTrash: root.requestEmptyTrash()
        onQuickLook: root.quickLook()
        onExtractTo: paths => root.extractTo(paths)
        onOpenCleanup: nav.go("folio:cleanup")
    }
}
