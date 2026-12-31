#include "QuickFind.h"

#include "Config.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QMimeDatabase>
#include <QStandardPaths>
#include <QUrl>
#include <QXmlStreamReader>
#include <QtConcurrent>

#include <algorithm>

namespace {
constexpr int kMaxResults = 40;
constexpr int kTimeBudgetMs = 2500;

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

QVariantList run(const QString &query, std::shared_ptr<std::atomic_bool> cancel)
{
    QVariantList out;
    QStringList seen;
    const auto add = [&](const QFileInfo &fi) {
        if (seen.contains(fi.absoluteFilePath()))
            return;
        seen.append(fi.absoluteFilePath());
        out.append(describe(fi));
    };

    const auto q = query.trimmed();
    for (const auto &p : recentFiles()) {
        const QFileInfo fi(p);
        if (q.isEmpty() ? out.size() < 12 : fi.fileName().contains(q, Qt::CaseInsensitive))
            add(fi);
    }
    if (q.isEmpty())
        return out;

    // nomes na pasta pessoal (sem entrar em pastas ocultas): primeiro os que começam com o termo
    QVariantList contains;
    QElapsedTimer clock;
    clock.start();
    QDirIterator it(QDir::homePath(), QDir::AllEntries | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext() && !*cancel && clock.elapsed() < kTimeBudgetMs && out.size() < kMaxResults) {
        it.next();
        const auto fi = it.fileInfo();
        if (fi.absoluteFilePath().contains(QLatin1String("/.")))
            continue;
        const auto name = fi.fileName();
        if (name.startsWith(q, Qt::CaseInsensitive))
            add(fi);
        else if (contains.size() < kMaxResults && name.contains(q, Qt::CaseInsensitive))
            contains.append(fi.absoluteFilePath());
    }
    for (const auto &p : std::as_const(contains)) {
        if (out.size() >= kMaxResults)
            break;
        add(QFileInfo(p.toString()));
    }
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
}

void QuickFind::search(const QString &query)
{
    cancel();
    m_cancel = std::make_shared<std::atomic_bool>(false);
    const auto gen = ++m_generation;
    if (!m_searching) {
        m_searching = true;
        emit searchingChanged();
    }
    auto *watcher = new QFutureWatcher<QVariantList>(this);
    connect(watcher, &QFutureWatcher<QVariantList>::finished, this, [this, watcher, gen] {
        watcher->deleteLater();
        if (gen != m_generation)
            return; // já existe uma busca mais nova
        m_results = watcher->result();
        m_searching = false;
        emit resultsChanged();
        emit searchingChanged();
    });
    watcher->setFuture(QtConcurrent::run(run, query, m_cancel));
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
