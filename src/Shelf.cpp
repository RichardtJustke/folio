#include "Shelf.h"

#include "Config.h"
#include "FileModel.h"

#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QtConcurrent>

namespace {
struct Checked {
    QStringList gone;
    QVariantList entries;
};
Checked check(const QStringList &paths)
{
    Checked out;
    for (const auto &p : paths) {
        const QFileInfo fi(p);
        const bool there = fi.exists() || fi.isSymLink();
        // sem a pasta pai pode ser um pendrive desconectado: o item espera, esmaecido
        if (!there && QFileInfo::exists(fi.absolutePath())) {
            out.gone.append(p);
            continue;
        }
        auto e = RowModel::entryToMap(FileModel::describe(p), int(out.entries.size()));
        e.insert("missing", !there);
        if (!there)
            e.insert("thumb", QString());
        out.entries.append(e);
    }
    return out;
}
}

Shelf::Shelf(QObject *parent) : QObject(parent)
{
    m_paths = Config::load().value("shelf").toVariant().toStringList();
    if (!m_paths.isEmpty())
        refresh();
}

int Shelf::add(const QStringList &paths)
{
    int added = 0;
    for (const auto &p : paths) {
        if (!p.startsWith('/') || p.contains("::") || m_paths.contains(p)) // dentro de compactado não há arquivo de verdade
            continue;
        m_paths.append(p);
        ++added;
    }
    if (added) {
        save();
        refresh();
    }
    return added;
}

int Shelf::addUrls(const QList<QUrl> &urls)
{
    QStringList paths;
    for (const auto &u : urls)
        if (u.isLocalFile())
            paths.append(QDir::cleanPath(u.toLocalFile()));
    return add(paths);
}

void Shelf::remove(const QString &path)
{
    if (!m_paths.removeOne(path))
        return;
    save();
    refresh();
}

void Shelf::clear()
{
    m_paths.clear();
    save();
    refresh();
}

void Shelf::refresh()
{
    const auto gen = ++m_generation;
    if (m_paths.isEmpty()) {
        m_entries.clear();
        emit changed();
        return;
    }
    // fora da interface: um item num servidor fora do ar faria a janela esperar
    auto *watcher = new QFutureWatcher<Checked>(this);
    connect(watcher, &QFutureWatcher<Checked>::finished, this, [this, watcher, gen] {
        watcher->deleteLater();
        if (gen != m_generation)
            return;
        const auto r = watcher->result();
        for (const auto &p : r.gone)
            m_paths.removeOne(p);
        if (!r.gone.isEmpty())
            save();
        m_entries = r.entries;
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run(check, m_paths));
}

void Shelf::save() const
{
    auto cfg = Config::load();
    if (m_paths.isEmpty())
        cfg.remove("shelf");
    else
        cfg.insert("shelf", QJsonArray::fromStringList(m_paths));
    Config::save(cfg);
}
