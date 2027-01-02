#include "FileModel.h"

#include <QRegularExpression>

#include "Config.h"
#include "QuickFind.h"
#include "Thumbnailer.h"

#include <QCollator>
#include <QDir>
#include <QDirIterator>
#include <QFutureWatcher>
#include <QJsonValue>
#include <QMimeDatabase>
#include <QReadWriteLock>

#include <dirent.h>
#include <numeric>

#include "Tags.h"
#include "FileOps.h"
#include <QStandardPaths>
#include <QStorageInfo>
#include <QFile>
#include <QJsonObject>
#include <QJsonDocument>
#include <QSaveFile>
#include <QtConcurrent>

namespace {

constexpr int kMaxSearchResults = 5000;

struct Listing {
    QList<FileEntry> entries;
    QString error;
    qint64 freeBytes = -1;
};

DateSection sectionFor(const QDateTime &dt, const QDate &today)
{
    const auto d = dt.date();
    if (d >= today)
        return DateSection::Today;
    if (d == today.addDays(-1))
        return DateSection::Yesterday;
    if (d > today.addDays(-7))
        return DateSection::LastWeek;
    return DateSection::Older;
}

QHash<QString, QString> xdgGlyphs()
{
    QHash<QString, QString> m;
    auto add = [&](QStandardPaths::StandardLocation loc, const QString &icon) {
        const auto p = QStandardPaths::writableLocation(loc);
        if (!p.isEmpty() && p != QDir::homePath())
            m.insert(p, icon);
    };
    add(QStandardPaths::DownloadLocation, "folder-download-symbolic");
    add(QStandardPaths::DocumentsLocation, "folder-documents-symbolic");
    add(QStandardPaths::DesktopLocation, "user-desktop-symbolic");
    add(QStandardPaths::MusicLocation, "folder-music-symbolic");
    add(QStandardPaths::PicturesLocation, "folder-pictures-symbolic");
    add(QStandardPaths::MoviesLocation, "folder-videos-symbolic");
    m.insert(QDir::homePath() + "/Público", "folder-publicshare-symbolic");
    m.insert(QDir::homePath() + "/Modelos", "folder-templates-symbolic");
    return m;
}

QDir::Filters filtersFor(bool showHidden)
{
    QDir::Filters f = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System;
    if (showHidden)
        f |= QDir::Hidden;
    return f;
}

// O que o mime diz de um arquivo, já pronto para a vista
struct Kind {
    QString mime, typeName, icon, preview;
    bool thumb = false;
};

Kind describeMime(const QMimeType &mime)
{
    Kind k;
    k.mime = mime.name();
    k.typeName = mime.comment();
    if (!k.typeName.isEmpty())
        k.typeName[0] = k.typeName[0].toUpper();
    k.icon = mime.iconName() + "," + mime.genericIconName() + ",text-x-generic";
    k.thumb = Thumbnailer::canThumbnail(k.mime);
    k.preview = Thumbnailer::isReadableImage(k.mime) ? QStringLiteral("image")
              : mime.inherits("text/plain") ? QStringLiteral("text")
              : k.thumb ? QStringLiteral("thumb") : QStringLiteral("icon");
    return k;
}

// Perguntar o mime arquivo por arquivo era o que mais pesava em pastas grandes. Arquivos com a mesma
// extensão têm o mesmo tipo, menos os que o banco reconhece pelo nome inteiro (CMakeLists.txt…).
Kind kindOf(const QFileInfo &fi)
{
    static const QMimeDatabase db;
    struct Special {
        QSet<QString> names;     // "cmakelists.txt"
        QSet<QString> compounds; // "tar.gz"
        QList<QRegularExpression> globs; // "readme*"
    };
    static const Special special = [] {
        Special s;
        for (const auto &type : db.allMimeTypes())
            for (const auto &g : type.globPatterns()) {
                const auto rest = g.startsWith("*.") ? g.mid(2) : g;
                const bool wild = rest.contains('*') || rest.contains('?') || rest.contains('[');
                if (wild)
                    s.globs.append(QRegularExpression::fromWildcard(g, Qt::CaseInsensitive));
                else if (!g.startsWith("*."))
                    s.names.insert(g.toLower());
                else if (rest.contains('.'))
                    s.compounds.insert(rest.toLower());
            }
        return s;
    }();

    const auto name = fi.fileName();
    const int dot = name.lastIndexOf('.');
    const auto ask = [&] { return describeMime(db.mimeTypeForFile(fi, QMimeDatabase::MatchExtension)); };
    if (dot <= 0 || !fi.isFile())
        return ask();
    const auto lower = name.toLower();
    if (special.names.contains(lower))
        return ask();
    for (const auto &re : special.globs)
        if (re.match(name).hasMatch())
            return ask();
    for (int at = lower.indexOf('.'); at >= 0 && at < dot; at = lower.indexOf('.', at + 1))
        if (special.compounds.contains(lower.mid(at + 1)))
            return ask();

    static QReadWriteLock lock;
    static QHash<QString, Kind> cache;
    const auto ext = name.mid(dot + 1); // com maiúsculas: ".C" e ".c" são tipos diferentes
    {
        QReadLocker l(&lock);
        if (const auto it = cache.constFind(ext); it != cache.constEnd())
            return *it;
    }
    const auto k = ask();
    QWriteLocker l(&lock);
    if (cache.size() > 2000) // extensões sem fim (".0001", ".0002"…)
        cache.clear();
    cache.insert(ext, k);
    return k;
}

// quantos itens há na pasta, sem abrir nem ordenar cada um
int countChildren(const QString &path, bool hidden)
{
    DIR *d = opendir(QFile::encodeName(path).constData());
    if (!d)
        return 0;
    int n = 0;
    while (const dirent *e = readdir(d)) {
        const char *name = e->d_name;
        if (name[0] == '.' && (!hidden || !name[1] || (name[1] == '.' && !name[2])))
            continue;
        ++n;
    }
    closedir(d);
    return n;
}

FileEntry makeEntry(const QFileInfo &fi, QDir::Filters filters, bool countItems, const QDate &today)
{
    static const auto glyphs = xdgGlyphs();

    FileEntry e;
    e.name = fi.fileName();
    e.path = fi.absoluteFilePath();
    e.location = Config::contract(fi.absolutePath());
    e.isDir = fi.isDir();
    e.isHidden = fi.isHidden();
    e.isSymlink = fi.isSymLink();
    e.modified = fi.lastModified();
    e.section = sectionFor(e.modified, today);
    e.tags = Tags::read(e.path);
    if (!e.isDir) {
        const int dot = e.name.lastIndexOf('.');
        e.extension = dot > 0 ? e.name.mid(dot) : QString();
    }
    if (e.isDir) {
        if (countItems)
            e.itemCount = countChildren(e.path, filters & QDir::Hidden);
        e.icon = QStringLiteral("folder");
        e.glyph = glyphs.value(e.path);
        e.typeName = QStringLiteral("Pasta");
        e.mime = QStringLiteral("inode/directory");
        e.preview = QStringLiteral("icon");
    } else {
        e.size = fi.size();
        const auto kind = kindOf(fi);
        e.mime = kind.mime;
        e.typeName = kind.typeName;
        e.icon = kind.icon;
        e.preview = kind.preview;
        if (kind.mime == "application/octet-stream" && fi.isExecutable())
            e.icon.prepend("application-x-executable,");
        e.isArchive = fi.isFile() && FileOps::isArchiveName(e.name);
        if (kind.thumb)
            e.thumb = Thumbnailer::encodeId(e.path) + "/" + QString::number(e.modified.toSecsSinceEpoch());
    }
    return e;
}

Listing listDirectory(const QString &path, bool showHidden)
{
    Listing out;
    QDir dir(path);
    if (!dir.exists()) {
        out.error = QStringLiteral("A pasta não existe.");
        return out;
    }
    if (!QFileInfo(path).isReadable()) {
        out.error = QStringLiteral("Sem permissão para ler esta pasta.");
        return out;
    }
    const auto filters = filtersFor(showHidden);
    const auto today = QDate::currentDate();
    const auto infos = dir.entryInfoList(filters, QDir::NoSort);
    out.entries.reserve(infos.size());
    for (const auto &fi : infos)
        out.entries.append(makeEntry(fi, filters, true, today));
    const QStorageInfo disk(path); // aqui, fora da interface: um servidor fora do ar faria isto esperar
    if (disk.isValid() && disk.isReady() && disk.bytesTotal() > 0)
        out.freeBytes = disk.bytesAvailable();
    return out;
}

Listing searchTree(const QString &root, const QString &query, bool showHidden, std::shared_ptr<std::atomic_bool> cancel)
{
    Listing out;
    const auto filters = filtersFor(showHidden);
    const auto today = QDate::currentDate();
    // "tag:Azul" procura pela etiqueta em vez do nome
    const bool byTag = query.startsWith(QLatin1String("tag:"), Qt::CaseInsensitive);
    const auto tag = byTag ? query.mid(4).trimmed() : QString();
    QDirIterator it(root, filters, QDirIterator::Subdirectories);
    while (it.hasNext() && !*cancel) {
        it.next();
        const auto fi = it.fileInfo();
        if (byTag ? !Tags::read(fi.absoluteFilePath()).contains(tag, Qt::CaseInsensitive)
                  : !fi.fileName().contains(query, Qt::CaseInsensitive))
            continue;
        out.entries.append(makeEntry(fi, filters, false, today));
        if (out.entries.size() >= kMaxSearchResults) {
            out.error = QStringLiteral("Mostrando os primeiros %1 resultados").arg(kMaxSearchResults);
            break;
        }
    }
    return out;
}

void sortEntries(QList<FileEntry> &entries, const QString &key, bool desc, bool grouped)
{
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    // a chave de cada nome é calculada uma vez só, em vez de a cada comparação
    const bool byType = key == "type";
    std::vector<QCollatorSortKey> names, types;
    names.reserve(entries.size());
    for (const auto &e : std::as_const(entries))
        names.push_back(collator.sortKey(e.name));
    if (byType) {
        QHash<QString, QCollatorSortKey> seen;
        types.reserve(entries.size());
        for (const auto &e : std::as_const(entries)) {
            auto it = seen.constFind(e.typeName);
            if (it == seen.constEnd())
                it = seen.insert(e.typeName, collator.sortKey(e.typeName));
            types.push_back(*it);
        }
    }
    const auto three = [](const auto &a, const auto &b) { return a < b ? -1 : b < a ? 1 : 0; };
    std::vector<int> order(entries.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int ia, int ib) {
        const auto &a = std::as_const(entries).at(ia), &b = std::as_const(entries).at(ib);
        if (grouped && a.section != b.section)
            return a.section < b.section;
        if (a.isDir != b.isDir)
            return a.isDir;
        int r = 0;
        if (key == "modified")
            r = three(a.modified, b.modified);
        else if (key == "size")
            r = a.isDir ? three(a.itemCount, b.itemCount) : three(a.size, b.size);
        else if (byType)
            r = types[ia].compare(types[ib]);
        if (r == 0)
            r = names[ia].compare(names[ib]);
        return desc ? r > 0 : r < 0;
    });
    QList<FileEntry> sorted;
    sorted.reserve(entries.size());
    for (const int i : order)
        sorted.append(std::as_const(entries).at(i));
    entries = std::move(sorted);
}

QString trashFilesDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Trash/files";
}

// Lista o conteúdo de um arquivo compactado (.zip, .tar.gz, .tar, .7z) como se fosse uma pasta
FileEntry archiveEntry(const QString &archivePath, const QString &name, qint64 size, const QDateTime &modified)
{
    static const QMimeDatabase mimeDb;
    FileEntry e;
    e.name = name;
    e.path = archivePath + "::" + name; // caminho virtual dentro do arquivo
    e.location = Config::contract(archivePath);
    e.isDir = false;
    e.isHidden = false;
    e.isSymlink = false;
    e.modified = modified;
    e.size = size;
    e.itemCount = -1;
    e.preview = "icon";
    const auto mime = mimeDb.mimeTypeForFile(name, QMimeDatabase::MatchExtension);
    e.icon = mime.iconName() + "," + mime.genericIconName() + ",text-x-generic";
    e.mime = mime.name();
    e.typeName = mime.comment();
    e.section = DateSection::Older;
    const int dot = e.name.lastIndexOf('.');
    e.extension = dot > 0 ? e.name.mid(dot) : QString();
    return e;
}

// "7z l -slt": blocos "Path = …", "Folder = +/-", "Size = …", "Modified = 2026-10-24 01:47:00"
Listing listWith7z(const QString &archivePath)
{
    Listing out;
    QProcess proc;
    proc.start(FileOps::sevenZipTool(), {"l", "-slt", "-p", "-ba", archivePath});
    proc.closeWriteChannel();
    if (!proc.waitForFinished(10000)) {
        proc.kill();
        out.error = QStringLiteral("Não foi possível ler o arquivo compactado.");
        return out;
    }
    const auto text = QString::fromLocal8Bit(proc.readAllStandardOutput() + proc.readAllStandardError());
    if (proc.exitCode() != 0) {
        out.error = text.contains("password", Qt::CaseInsensitive) || text.contains("encrypted", Qt::CaseInsensitive)
                  ? QStringLiteral("Arquivo protegido por senha.")
                  : QStringLiteral("Não foi possível ler o arquivo compactado.");
        return out;
    }
    QString path;
    qint64 size = 0;
    bool folder = false;
    QDateTime modified;
    const auto flush = [&] {
        if (!path.isEmpty() && !folder)
            out.entries.append(archiveEntry(archivePath, path, size, modified));
        path.clear();
        size = 0;
        folder = false;
        modified = {};
    };
    for (const auto &raw : text.split('\n')) {
        const auto line = raw.trimmed();
        if (line.isEmpty()) { flush(); continue; }
        const auto key = line.section(" = ", 0, 0);
        const auto value = line.section(" = ", 1);
        if (key == "Path") { flush(); path = value; }
        else if (key == "Folder") folder = value == "+";
        else if (key == "Attributes") folder = folder || value.startsWith('D');
        else if (key == "Size") size = value.toLongLong();
        else if (key == "Modified") modified = QDateTime::fromString(value.left(19), "yyyy-MM-dd HH:mm:ss");
    }
    flush();
    return out;
}

Listing listArchive(const QString &archivePath)
{
    Listing out;
    const QFileInfo fi(archivePath);
    if (!fi.exists() || !fi.isFile()) {
        out.error = QStringLiteral("Arquivo não encontrado.");
        return out;
    }
    const QString suffix = fi.suffix().toLower();

    // .7z e .rar: o 7z lê todas as versões (RAR5 inclusive) e dá tamanho e data de cada item
    if ((suffix == "7z" || suffix == "rar") && !FileOps::sevenZipTool().isEmpty())
        return listWith7z(archivePath);

    QString prog;
    QStringList args;
    if (suffix == "zip") {
        if (QStandardPaths::findExecutable("unzip").isEmpty()) {
            out.error = QStringLiteral("Instale 'unzip' para navegar em arquivos .zip");
            return out;
        }
        prog = "unzip";
        args = {"-l", archivePath};
    } else {
        if (QStandardPaths::findExecutable("bsdtar").isEmpty()) {
            out.error = QStringLiteral("Instale 'bsdtar' para navegar em arquivos compactados");
            return out;
        }
        prog = "bsdtar";
        args = {"-tf", archivePath};
    }

    QProcess proc;
    proc.start(prog, args);
    if (!proc.waitForFinished(5000)) {
        out.error = QStringLiteral("Não foi possível ler o arquivo compactado.");
        return out;
    }
    const auto output = QString::fromLocal8Bit(proc.readAllStandardOutput());
    const auto lines = output.split('\n', Qt::SkipEmptyParts);
    const auto today = QDate::currentDate();

    for (const auto &line : lines) {
        QString name = line;
        qint64 size = 0;
        QDateTime when(today, QTime(0, 0));
        if (suffix == "zip") { // "  123  2024-01-31 10:20   nome com espaços.txt"; o resto é cabeçalho e total
            static const QRegularExpression row(QStringLiteral("^\\s*(\\d+)\\s+(\\d{4}-\\d\\d-\\d\\d|\\d\\d-\\d\\d-\\d{2,4})\\s+(\\d\\d:\\d\\d)\\s{1,3}(.+)$"));
            const auto m = row.match(line);
            if (!m.hasMatch())
                continue;
            size = m.captured(1).toLongLong();
            const auto date = QDateTime::fromString(m.captured(2) + " " + m.captured(3), "yyyy-MM-dd HH:mm");
            if (date.isValid())
                when = date;
            name = m.captured(4);
        }
        if (name.endsWith('/'))
            continue;
        FileEntry e;
        e.name = name;
        e.path = archivePath + "::" + name; // caminho virtual dentro do arquivo
        e.location = Config::contract(archivePath);
        e.isDir = false;
        e.isHidden = false;
        e.isSymlink = false;
        e.modified = when;
        e.size = size;
        e.itemCount = -1;
        e.preview = "icon";
        e.icon = "text-x-generic";
        e.mime = "application/octet-stream";
        e.typeName = "Arquivo";
        e.section = DateSection::Older;
        const int dot = e.name.lastIndexOf('.');
        e.extension = dot > 0 ? e.name.mid(dot) : QString();
        out.entries.append(e);
    }
    return out;
}

Listing listSmart(const QString &query)
{
    Listing out;
    // smart folders: busca na pasta pessoal, filtrando por nome ou tag:xxx
    const QString root = QDir::homePath();
    const auto filters = filtersFor(false);
    const auto today = QDate::currentDate();
    const bool byTag = query.startsWith(QLatin1String("tag:"), Qt::CaseInsensitive);
    const auto tag = byTag ? query.mid(4).trimmed() : QString();
    QDirIterator it(root, filters, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const auto fi = it.fileInfo();
        bool match;
        if (byTag)
            match = Tags::read(fi.absoluteFilePath()).contains(tag, Qt::CaseInsensitive);
        else
            match = fi.fileName().contains(query, Qt::CaseInsensitive);
        if (!match)
            continue;
        FileEntry e = makeEntry(fi, filters, false, today);
        e.location = Config::contract(fi.absolutePath());
        out.entries.append(e);
        if (out.entries.size() >= 500)
            break;
    }
    return out;
}

// Recentes: o que foi adicionado há pouco (baixado, copiado, criado), não o que foi aberto.
// A data mostrada e usada na ordenação é a de chegada.
Listing listRecent()
{
    Listing out;
    const auto today = QDate::currentDate();
    for (const auto &[when, path] : recentlyAdded(200)) {
        FileEntry e = makeEntry(QFileInfo(path), filtersFor(false), true, today);
        e.modified = when;
        e.section = sectionFor(when, today);
        out.entries.append(e);
    }
    return out;
}

}

FileEntry FileModel::describe(const QString &path)
{
    return makeEntry(QFileInfo(path), filtersFor(true), false, QDate::currentDate());
}

FileModel::FileModel(QObject *parent) : QObject(parent), m_cancel(std::make_shared<std::atomic_bool>(false))
{
    const auto cfg = Config::load();
    m_showHidden = cfg.value("showHidden").toBool();
    m_showExtensions = cfg.value("showExtensions").toBool(true);
    m_groupByDate = cfg.value("groupByDate").toBool(true);
    m_sortKey = cfg.value("sortKey").toString("name");
    m_sortDesc = cfg.value("sortDescending").toBool(false);
    m_viewMode = cfg.value("viewMode").toString("grid");

    m_debounce.setSingleShot(true);
    m_debounce.setInterval(120);
    connect(&m_debounce, &QTimer::timeout, this, &FileModel::reload);
    m_searchDebounce.setSingleShot(true);
    m_searchDebounce.setInterval(250);
    connect(&m_searchDebounce, &QTimer::timeout, this, &FileModel::reload);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    m_freshTimer.setSingleShot(true);
    m_freshTimer.setInterval(1500);
    connect(&m_freshTimer, &QTimer::timeout, this, [this] { m_fresh.clear(); });
}

FileModel::~FileModel()
{
    *m_cancel = true;
}

// vista de cada pasta: {"/caminho": {"view", "sort", "desc", "group", "at"}}
static QString viewsFile()
{
    return QFileInfo(Config::path()).absolutePath() + "/views.json";
}

static QJsonObject loadViews()
{
    QFile f(viewsFile());
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

bool FileModel::hasFolderView() const
{
    return m_folderViews && !m_temporaryView && !m_path.isEmpty() && !m_path.startsWith(QLatin1String("folio:"));
}

void FileModel::saveView() const
{
    if (!hasFolderView()) {
        persist("viewMode", m_viewMode);
        persist("sortKey", m_sortKey);
        persist("sortDescending", m_sortDesc);
        persist("groupByDate", m_groupByDate);
        return;
    }
    auto views = loadViews();
    views.insert(m_path, QJsonObject{{"view", m_viewMode}, {"sort", m_sortKey}, {"desc", m_sortDesc},
                                     {"group", m_groupByDate}, {"at", QDateTime::currentSecsSinceEpoch()}});
    while (views.size() > 1000) { // a mexida há mais tempo sai
        auto oldest = views.begin();
        for (auto it = views.begin(); it != views.end(); ++it)
            if (it->toObject().value("at").toInteger() < oldest->toObject().value("at").toInteger())
                oldest = it;
        views.erase(oldest);
    }
    QSaveFile f(viewsFile());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(views).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

void FileModel::applyView()
{
    const auto own = loadViews().value(m_path).toObject();
    const auto cfg = Config::load();
    const auto view = own.value("view").toString(cfg.value("viewMode").toString("grid"));
    const auto sort = own.value("sort").toString(cfg.value("sortKey").toString("name"));
    const bool desc = own.value("desc").toBool(cfg.value("sortDescending").toBool(false));
    const bool group = own.value("group").toBool(cfg.value("groupByDate").toBool(true));
    if (group != m_groupByDate) {
        m_groupByDate = group;
        emit groupByDateChanged();
    }
    if (sort != m_sortKey || desc != m_sortDesc) {
        m_sortKey = sort;
        m_sortDesc = desc;
        emit sortChanged();
    }
    if (view != m_viewMode) {
        m_rows.rebuild({}, m_columns, m_groupByDate); // não monta os itens da pasta anterior na vista nova
        m_viewMode = view;
        emit viewModeChanged();
    }
}

void FileModel::useViewEverywhere()
{
    persist("viewMode", m_viewMode);
    persist("sortKey", m_sortKey);
    persist("sortDescending", m_sortDesc);
    persist("groupByDate", m_groupByDate);
    QFile::remove(viewsFile());
}

void FileModel::persist(const QString &key, const QJsonValue &value) const
{
    if (m_temporaryView)
        return;
    auto cfg = Config::load();
    cfg.insert(key, value);
    Config::save(cfg);
}

void FileModel::setPath(const QString &path)
{
    const auto clean = path.startsWith(QLatin1String("folio:")) ? path : QDir::cleanPath(path);
    if (clean == m_path)
        return;
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());
    m_path = clean;
    m_viewPending = hasFolderView();
    // caminhos virtuais (Recentes, Smart folders, arquivos compactados) não têm watcher
    if (!m_path.startsWith("folio:") && !m_path.contains("::"))
        m_watcher.addPath(m_path);
    m_selected.clear();
    m_current = -1;
    m_anchor = -1;
    m_renamingPath.clear();
    m_pendingSelect.clear();
    if (!m_query.isEmpty()) {
        m_query.clear();
        emit searchChanged();
    }
    emit pathChanged();
    emit currentIndexChanged();
    emit renamingPathChanged();
    bumpSelection();
    reload();
}

QString FileModel::title() const
{
    if (m_path.contains("::"))
        return QFileInfo(m_path.section("::", 0, 0)).fileName() + " (arquivo compactado)";
    if (m_path == "folio:recent")
        return QStringLiteral("Recentes");
    if (m_path == "folio:home")
        return QStringLiteral("Início");
    if (m_path == "folio:cleanup")
        return QStringLiteral("Limpeza de disco");
    if (m_path == "/")
        return QStringLiteral("Computador");
    if (m_path == QDir::homePath())
        return qEnvironmentVariable("USER", "Início");
    if (isTrash())
        return QStringLiteral("Lixeira");
    return QFileInfo(m_path).fileName();
}

bool FileModel::isTrash() const
{
    return m_path == trashFilesDir();
}

void FileModel::setShowHidden(bool v)
{
    if (v == m_showHidden)
        return;
    m_showHidden = v;
    persist("showHidden", v);
    emit showHiddenChanged();
    reload();
}

void FileModel::setShowExtensions(bool v)
{
    if (v == m_showExtensions)
        return;
    m_showExtensions = v;
    persist("showExtensions", v);
    emit showExtensionsChanged();
}

void FileModel::setGroupByDate(bool v)
{
    if (v == m_groupByDate)
        return;
    m_groupByDate = v;
    saveView();
    emit groupByDateChanged();
    refilter();
}

void FileModel::sortBy(const QString &key)
{
    if (key == m_sortKey) {
        m_sortDesc = !m_sortDesc;
    } else {
        m_sortKey = key;
        m_sortDesc = key == "modified" || key == "size"; // mais recentes/maiores primeiro
    }
    saveView();
    emit sortChanged();
    refilter();
}

void FileModel::setViewMode(const QString &m)
{
    if (m == m_viewMode)
        return;
    m_viewMode = m;
    saveView();
    emit viewModeChanged();
}

void FileModel::setSearchQuery(const QString &q)
{
    if (q == m_query)
        return;
    const bool wasRecursiveSearch = m_recursive && !m_query.isEmpty();
    m_query = q;
    emit searchChanged();
    if (m_recursive && !m_query.isEmpty())
        m_searchDebounce.start();
    else if (wasRecursiveSearch)
        reload(); // volta para a listagem normal da pasta
    else
        refilter();
}

void FileModel::setSearchRecursive(bool v)
{
    if (v == m_recursive)
        return;
    m_recursive = v;
    emit searchChanged();
    if (!m_query.isEmpty())
        reload();
}

void FileModel::setColumns(int c)
{
    c = qMax(1, c);
    if (c == m_columns)
        return;
    m_columns = c;
    emit columnsChanged();
    rebuildRows();
}

void FileModel::setCurrentIndex(int i)
{
    if (i == m_current)
        return;
    m_current = i;
    emit currentIndexChanged();
}

void FileModel::setRenamingPath(const QString &p)
{
    if (p == m_renamingPath)
        return;
    m_renamingPath = p;
    emit renamingPathChanged();
}

void FileModel::reload()
{
    if (m_path.isEmpty())
        return;
    *m_cancel = true;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    const auto gen = ++m_generation;
    if (!m_loading) {
        m_loading = true;
        emit loadingChanged();
    }
    auto *watcher = new QFutureWatcher<Listing>(this);
    connect(watcher, &QFutureWatcher<Listing>::finished, this, [this, watcher, gen] {
        auto res = watcher->result();
        watcher->deleteLater();
        if (gen == m_generation)
            m_freeBytes = res.freeBytes;
        applyEntries(std::move(res.entries), res.error, gen);
    });
    if (m_recursive && !m_query.isEmpty())
        watcher->setFuture(QtConcurrent::run(searchTree, m_path, m_query, m_showHidden, m_cancel));
    else if (m_path == "folio:recent")
        watcher->setFuture(QtConcurrent::run(listRecent));
    else if (m_path == "folio:home" || m_path == "folio:cleanup") // páginas próprias: não listam arquivos
        watcher->setFuture(QtConcurrent::run([] { return Listing{}; }));
    else if (m_path.startsWith("folio:smart:"))
        watcher->setFuture(QtConcurrent::run(listSmart, m_path.mid(12)));
    else if (m_path.contains("::"))
        watcher->setFuture(QtConcurrent::run(listArchive, m_path.section("::", 0, 0)));
    else
        watcher->setFuture(QtConcurrent::run(listDirectory, m_path, m_showHidden));
}

void FileModel::applyEntries(QList<FileEntry> entries, const QString &error, quint64 generation)
{
    if (generation != m_generation)
        return; // resultado obsoleto
    m_loading = false;
    emit loadingChanged();

    emit reloaded();

    // o disco avisou, mas nada do que aparece mudou (comum com downloads em andamento)
    if (m_knownDir == m_path && m_query.isEmpty() && m_pendingSelect.isEmpty() && error == m_error && entries == m_all)
        return;

    // itens que surgiram numa pasta já listada (para animar a entrada); busca e primeira listagem não contam
    m_fresh.clear();
    QSet<QString> now;
    for (const auto &e : std::as_const(entries))
        now.insert(e.path);
    if (m_knownDir == m_path && m_query.isEmpty()) {
        int n = 0;
        for (const auto &e : std::as_const(entries))
            if (!m_known.contains(e.path) && n < 24)
                m_fresh.insert(e.path, n++);
    }
    m_known = now;
    m_knownDir = m_query.isEmpty() ? m_path : QString();
    if (!m_fresh.isEmpty())
        m_freshTimer.start();

    m_all = std::move(entries);
    m_error = error;
    if (m_viewPending) {
        m_viewPending = false;
        applyView();
    }
    refilter();
}

void FileModel::refilter()
{
    const auto currentPath = (m_current >= 0 && m_current < m_entries.size()) ? m_entries.at(m_current).path : QString();

    if (m_query.isEmpty() || m_recursive) {
        m_entries = m_all;
    } else {
        m_entries.clear();
        const bool byTag = m_query.startsWith(QLatin1String("tag:"), Qt::CaseInsensitive); // "tag:Azul"
        const auto tag = m_query.mid(4).trimmed();
        for (const auto &e : std::as_const(m_all))
            if (byTag ? e.tags.contains(tag, Qt::CaseInsensitive) : e.name.contains(m_query, Qt::CaseInsensitive))
                m_entries.append(e);
    }
    if (m_dirsOnly || !m_nameFilters.isEmpty())
        m_entries.removeIf([this](const FileEntry &e) { return !passesFilters(e); });
    if (m_path == "folio:recent") // sempre o mais novo primeiro, sem separar pastas
        std::stable_sort(m_entries.begin(), m_entries.end(),
                         [](const FileEntry &a, const FileEntry &b) { return a.modified > b.modified; });
    else
        sortEntries(m_entries, m_sortKey, m_sortDesc, m_groupByDate);

    QSet<QString> alive;
    for (const auto &e : std::as_const(m_entries))
        alive.insert(e.path);
    m_selected.intersect(alive);

    m_current = -1;
    for (int i = 0; i < m_entries.size(); ++i) {
        const auto &p = m_entries.at(i).path;
        if (!m_pendingSelect.isEmpty() && p == m_pendingSelect) {
            m_selected = {p};
            m_current = i;
            m_pendingSelect.clear();
            break;
        }
        if (p == currentPath)
            m_current = i;
    }
    m_anchor = m_current;

    ++m_revision;
    rebuildRows();
    emit entriesChanged();
    emit currentIndexChanged();
    bumpSelection();
}

bool FileModel::passesFilters(const FileEntry &e) const
{
    if (e.isDir)
        return true;
    if (m_dirsOnly)
        return false;
    if (m_nameFilters.isEmpty())
        return true;
    for (const auto &f : m_nameFilters) {
        if (f.startsWith(QLatin1String("mime:"))) {
            const auto m = f.mid(5);
            if (m.endsWith("/*") ? e.mime.startsWith(m.chopped(1)) : (e.mime == m || QMimeDatabase().mimeTypeForName(e.mime).inherits(m)))
                return true;
        } else if (QRegularExpression::fromWildcard(f, Qt::CaseInsensitive).match(e.name).hasMatch()) {
            return true;
        }
    }
    return false;
}

void FileModel::setNameFilters(const QStringList &v)
{
    if (v == m_nameFilters)
        return;
    m_nameFilters = v;
    emit filtersChanged();
    refilter();
}

void FileModel::setDirsOnly(bool v)
{
    if (v == m_dirsOnly)
        return;
    m_dirsOnly = v;
    emit filtersChanged();
    refilter();
}

void FileModel::rebuildRows()
{
    m_rows.rebuild(m_entries, m_columns, m_groupByDate);
}

void FileModel::bumpSelection()
{
    ++m_selectionRevision;
    emit selectionChanged();
}

QVariantMap FileModel::entry(int index) const
{
    if (index < 0 || index >= m_entries.size())
        return {};
    return RowModel::entryToMap(m_entries.at(index), index);
}

bool FileModel::isSelected(int index) const
{
    return index >= 0 && index < m_entries.size() && m_selected.contains(m_entries.at(index).path);
}

void FileModel::select(int index, int modifiers)
{
    if (index < 0 || index >= m_entries.size()) {
        clearSelection();
        return;
    }
    const auto &p = m_entries.at(index).path;
    if (modifiers & Qt::ShiftModifier && m_anchor >= 0) {
        if (!(modifiers & Qt::ControlModifier))
            m_selected.clear();
        const int a = qMin(m_anchor, index), b = qMax(m_anchor, index);
        for (int i = a; i <= b; ++i)
            m_selected.insert(m_entries.at(i).path);
    } else if (modifiers & Qt::ControlModifier) {
        if (!m_selected.remove(p))
            m_selected.insert(p);
        m_anchor = index;
    } else {
        m_selected = {p};
        m_anchor = index;
    }
    setCurrentIndex(index);
    bumpSelection();
}

void FileModel::invertSelection()
{
    QSet<QString> next;
    for (const auto &e : std::as_const(m_entries))
        if (!m_selected.contains(e.path))
            next.insert(e.path);
    m_selected = next;
    bumpSelection();
}

int FileModel::selectMatching(const QString &pattern)
{
    const QRegularExpression re(QRegularExpression::wildcardToRegularExpression(pattern.trimmed()),
                                QRegularExpression::CaseInsensitiveOption);
    m_selected.clear();
    for (const auto &e : std::as_const(m_entries))
        if (re.match(e.name).hasMatch())
            m_selected.insert(e.path);
    bumpSelection();
    return m_selected.size();
}

void FileModel::selectAll()
{
    for (const auto &e : std::as_const(m_entries))
        m_selected.insert(e.path);
    bumpSelection();
}

void FileModel::clearSelection()
{
    if (m_selected.isEmpty())
        return;
    m_selected.clear();
    bumpSelection();
}

void FileModel::selectPath(const QString &path)
{
    if (path.isEmpty())
        return;
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).path == path) {
            select(i);
            return;
        }
    }
    m_pendingSelect = path; // seleciona quando aparecer no próximo reload
}

qint64 FileModel::selectedBytes() const
{
    qint64 sum = 0;
    if (!m_selected.isEmpty())
        for (const auto &e : m_entries)
            if (!e.isDir && m_selected.contains(e.path))
                sum += e.size;
    return sum;
}

QStringList FileModel::selectedPaths() const
{
    QStringList out;
    for (const auto &e : m_entries) // preserva a ordem de exibição
        if (m_selected.contains(e.path))
            out.append(e.path);
    return out;
}

QVariantList FileModel::selectedEntries(int limit) const
{
    QVariantList out;
    for (int i = 0; i < m_entries.size() && out.size() < limit; ++i)
        if (m_selected.contains(m_entries.at(i).path))
            out.append(RowModel::entryToMap(m_entries.at(i), i));
    return out;
}

void FileModel::moveCurrent(int delta, int modifiers)
{
    if (m_entries.isEmpty())
        return;
    const int next = m_current < 0 ? 0 : qBound(0, m_current + delta, int(m_entries.size()) - 1);
    select(next, modifiers & Qt::ShiftModifier);
}

void FileModel::moveRow(int direction, int modifiers)
{
    if (m_current < 0) {
        moveCurrent(0, modifiers);
        return;
    }
    const int target = m_rows.verticalNeighbor(m_current, direction);
    if (target >= 0)
        select(target, modifiers & Qt::ShiftModifier);
}

void FileModel::beginRubberBand(bool additive)
{
    m_bandBase = additive ? m_selected : QSet<QString>();
}

void FileModel::updateRubberBand(qreal x1, qreal y1, qreal x2, qreal y2, qreal headerHeight, qreal rowHeight, qreal cellWidth)
{
    auto sel = m_bandBase;
    int last = -1;
    for (int i : m_rows.entriesInRegion(x1, y1, x2, y2, headerHeight, rowHeight, cellWidth)) {
        const auto &p = m_entries.at(i).path;
        if (m_bandBase.contains(p))
            sel.remove(p); // Ctrl+retângulo inverte
        else
            sel.insert(p);
        last = i;
    }
    if (sel == m_selected)
        return;
    m_selected = sel;
    if (last >= 0) { // sem emitir: evita rolar a vista durante o arraste
        m_current = last;
        m_anchor = last;
    }
    bumpSelection();
}
