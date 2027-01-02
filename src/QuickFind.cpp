#include "QuickFind.h"

#include "Config.h"
#include "FileIndex.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QMimeDatabase>
#include <QMutex>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QCoreApplication>
#include <QUrl>
#include <QXmlStreamReader>
#include <QtConcurrent>

#include <algorithm>

namespace {
constexpr int kMaxResults = 60;

QVariantMap describe(const QFileInfo &fi)
{
    static const QMimeDatabase mimeDb;
    QString icon = QStringLiteral("folder");
    if (!fi.isDir()) {
        const auto mime = mimeDb.mimeTypeForFile(fi, QMimeDatabase::MatchExtension);
        icon = mime.iconName() + "," + mime.genericIconName() + ",text-x-generic";
    }
    return {{"path", fi.absoluteFilePath()}, {"name", fi.fileName()},
            {"location", Config::contract(fi.absolutePath())}, {"isDir", fi.isDir()}, {"icon", icon}};
}

// recentes do freedesktop, mais novos primeiro, só os que ainda existem
QList<QPair<QDateTime, QString>> recentBookmarks(int limit)
{
    QFile f(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/recently-used.xbel");
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QList<QPair<QDateTime, QString>> items;
    QXmlStreamReader xml(&f);
    while (!xml.atEnd() && !xml.hasError()) {
        xml.readNext();
        if (!xml.isStartElement() || xml.name() != QLatin1String("bookmark"))
            continue;
        const QUrl url(xml.attributes().value("href").toString());
        if (url.isLocalFile())
            items.append({QDateTime::fromString(xml.attributes().value("modified").toString(), Qt::ISODate),
                          url.toLocalFile()});
    }
    std::sort(items.begin(), items.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    QList<QPair<QDateTime, QString>> out;
    QSet<QString> seen;
    for (const auto &item : std::as_const(items)) {
        if (seen.contains(item.second) || !QFileInfo::exists(item.second))
            continue;
        seen.insert(item.second);
        out.append(item);
        if (out.size() >= limit)
            break;
    }
    return out;
}

QStringList recentFiles()
{
    QStringList out;
    for (const auto &item : recentBookmarks(200))
        out.append(item.second);
    return out;
}

// índice da pasta pessoal, compartilhado pelas janelas do processo
struct SharedIndex {
    QMutex mutex; // protege ptr e built
    QMutex building; // uma varredura por vez
    FileIndex::Ptr ptr;
    QElapsedTimer built;
    QElapsedTimer used;
};
SharedIndex &shared()
{
    static SharedIndex s;
    return s;
}

QString indexFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/folio/index.bin";
}

void rebuildIndex()
{
    auto &s = shared();
    const auto fresh = FileIndex::build(QDir::homePath());
    {
        QMutexLocker lock(&s.mutex);
        s.ptr = fresh;
        s.built.start();
    }
    QDir().mkpath(QFileInfo(indexFile()).absolutePath());
    fresh->save(indexFile());
}

// o que houver: memória, depois o cache em disco; na primeira vez de todas, varre agora
FileIndex::Ptr currentIndex()
{
    auto &s = shared();
    {
        QMutexLocker lock(&s.mutex);
        if (s.ptr)
            return s.ptr; // mesmo com uma varredura em andamento: o resultado novo chega depois
    }
    QMutexLocker building(&s.building);
    {
        QMutexLocker lock(&s.mutex);
        if (!s.ptr)
            s.ptr = FileIndex::load(indexFile(), QDir::homePath());
        if (s.ptr)
            return s.ptr;
    }
    rebuildIndex();
    QMutexLocker lock(&s.mutex);
    return s.ptr;
}

struct Found {
    QVariantList items;
    int total = 0;
};

Found run(const QString &query, const FileIndex::Filter &filter, std::shared_ptr<std::atomic_bool> cancel)
{
    Found out;
    const auto q = query.trimmed();
    const auto recents = recentFiles();
    if (q.isEmpty() && filter.empty()) {
        for (const auto &p : recents.mid(0, 12))
            out.items.append(describe(QFileInfo(p)));
        return out;
    }
    QSet<QString> seen;
    const auto add = [&](const QString &path, const FileIndex::Hit *hit) {
        if (seen.contains(path))
            return;
        seen.insert(path);
        const QFileInfo fi(path);
        auto item = describe(fi);
        item.insert("rich", FileIndex::highlight(fi.fileName(), q));
        item.insert("size", hit ? hit->size : fi.size());
        item.insert("modified", hit ? hit->modified : fi.lastModified());
        out.items.append(item);
    };
    const auto found = currentIndex()->search(q, filter, kMaxResults, recents, cancel);
    if (*cancel)
        return out;
    // recentes fora da pasta pessoal (outro disco, servidor) não estão no índice
    const auto home = QDir::homePath() + "/";
    const auto words = FileIndex::terms(q);
    for (const auto &p : recents) {
        if (p.startsWith(home))
            continue;
        const QFileInfo fi(p);
        const auto folded = FileIndex::fold(fi.fileName());
        if (!std::all_of(words.begin(), words.end(), [&](const QString &w) { return folded.contains(w); })
            || !FileIndex::matchesKind(fi.fileName(), fi.isDir(), filter.kind) || fi.size() < filter.minSize
            || (filter.days > 0 && fi.lastModified().daysTo(QDateTime::currentDateTime()) > filter.days))
            continue;
        add(p, nullptr);
    }
    out.total = found.total + int(out.items.size());
    for (const auto &h : found.hits)
        add(h.path, &h);
    return out;
}
}

namespace {

// Data em que o item apareceu na pasta: o "nascimento" do arquivo (baixado, copiado, extraído);
// sem suporte do sistema de arquivos, cai na modificação.
QDateTime addedAt(const QFileInfo &fi)
{
    const auto birth = fi.birthTime();
    return birth.isValid() ? birth : fi.lastModified();
}

void scanAdded(const QString &dir, const QDateTime &dirAdded, int depth, QList<QPair<QDateTime, QString>> &out)
{
    const auto infos = QDir(dir).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::NoSort);
    for (const auto &fi : infos) {
        if (out.size() > 60000)
            return;
        const auto name = fi.fileName();
        // lixo de download incompleto e dependências não são "coisas que eu adicionei"
        if (name == "node_modules" || name.endsWith(".part") || name.endsWith(".crdownload"))
            continue;
        const auto when = addedAt(fi);
        // o que chegou junto com a pasta (extraída, copiada, clonada) já está representado por ela
        const bool cameWithDir = dirAdded.isValid() && qAbs(dirAdded.secsTo(when)) < 180;
        if (!cameWithDir)
            out.append({when, fi.absoluteFilePath()});
        // repositórios entram como uma pasta só: o que o git e o build mexem lá dentro não interessa
        if (depth > 0 && fi.isDir() && !fi.isSymLink() && !QFileInfo::exists(fi.absoluteFilePath() + "/.git"))
            scanAdded(fi.absoluteFilePath(), when, depth - 1, out);
    }
}

}

QList<QPair<QDateTime, QString>> recentlyAdded(int limit)
{
    QStringList roots;
    for (const auto loc : {QStandardPaths::DownloadLocation, QStandardPaths::DesktopLocation,
                           QStandardPaths::DocumentsLocation, QStandardPaths::PicturesLocation,
                           QStandardPaths::MoviesLocation, QStandardPaths::MusicLocation}) {
        const auto p = QStandardPaths::writableLocation(loc);
        if (!p.isEmpty() && p != QDir::homePath() && !roots.contains(p))
            roots.append(p);
    }
    QList<QPair<QDateTime, QString>> out;
    for (const auto &root : std::as_const(roots))
        scanAdded(root, {}, 3, out);
    // soltos na pasta pessoal também contam (só arquivos)
    for (const auto &fi : QDir::home().entryInfoList(QDir::Files, QDir::NoSort))
        out.append({addedAt(fi), fi.absoluteFilePath()});
    const auto n = qMin<qsizetype>(limit, out.size());
    std::partial_sort(out.begin(), out.begin() + n, out.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    out.resize(n);
    return out;
}

void QuickFind::requestAdded(int limit)
{
    auto *watcher = new QFutureWatcher<QVariantList>(this);
    connect(watcher, &QFutureWatcher<QVariantList>::finished, this, [this, watcher] {
        emit addedReady(watcher->result());
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([limit] {
        QVariantList out;
        for (const auto &[when, path] : recentlyAdded(limit)) {
            auto item = describe(QFileInfo(path));
            item.insert("used", when.toLocalTime());
            out.append(item);
        }
        return out;
    }));
}

QuickFind::QuickFind(QObject *parent) : QObject(parent) {}

QuickFind::~QuickFind()
{
    cancel();
}

void QuickFind::cancel()
{
    if (m_cancel)
        *m_cancel = true;
    m_open = false;
    // parado por 2 min, o índice sai da memória (continua no disco)
    shared().used.start();
    QTimer::singleShot(120000, qApp, [] {
        auto &s = shared();
        if (s.used.elapsed() < 119000)
            return;
        QMutexLocker lock(&s.mutex);
        s.ptr.reset();
    });
}

void QuickFind::prepare()
{
    m_open = true;
    auto &s = shared();
    {
        QMutexLocker lock(&s.mutex);
        if (s.ptr && s.built.isValid() && s.built.elapsed() < 15000)
            return;
    }
    auto *watcher = new QFutureWatcher<bool>(this);
    connect(watcher, &QFutureWatcher<bool>::finished, this, [this, watcher] {
        const bool rebuilt = watcher->result();
        watcher->deleteLater();
        if (rebuilt && m_open && (!m_query.trimmed().isEmpty() || !m_filters.isEmpty()))
            search(m_query, m_filters);
    });
    watcher->setFuture(QtConcurrent::run([] {
        currentIndex(); // deixa o do disco pronto para as primeiras letras
        auto &s = shared();
        QMutexLocker building(&s.building);
        {
            QMutexLocker lock(&s.mutex);
            if (s.built.isValid() && s.built.elapsed() < 15000)
                return false; // acabou de ser refeito
        }
        rebuildIndex();
        return true;
    }));
}

void QuickFind::search(const QString &query, const QVariantMap &filters)
{
    cancel();
    m_open = true;
    m_query = query;
    m_filters = filters;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    const auto gen = ++m_generation;
    if (!m_searching) {
        m_searching = true;
        emit searchingChanged();
    }
    FileIndex::Filter filter{filters.value("kind").toString(), filters.value("minSize").toLongLong(), filters.value("days").toInt()};
    auto *watcher = new QFutureWatcher<Found>(this);
    connect(watcher, &QFutureWatcher<Found>::finished, this, [this, watcher, gen] {
        watcher->deleteLater();
        if (gen != m_generation)
            return; // já existe uma busca mais nova
        const auto found = watcher->result();
        m_results = found.items;
        m_total = found.total;
        m_searching = false;
        emit resultsChanged();
        emit searchingChanged();
    });
    watcher->setFuture(QtConcurrent::run(run, query, filter, m_cancel));
}

QVariantList QuickFind::recent(int limit)
{
    QVariantList out;
    for (const auto &[when, path] : recentBookmarks(limit)) {
        auto item = describe(QFileInfo(path));
        item.insert("used", when.toLocalTime());
        out.append(item);
    }
    return out;
}
