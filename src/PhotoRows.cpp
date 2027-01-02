#include "PhotoRows.h"

#include "Thumbnailer.h"

#include <QFutureWatcher>
#include <QImageReader>
#include <QLocale>
#include <QtConcurrent>

#include <algorithm>

namespace {
bool isPhoto(const FileEntry &e)
{
    return !e.isDir && !e.thumb.isEmpty() && (e.mime.startsWith("image/") || e.mime.startsWith("video/"));
}
QString keyOf(const FileEntry &e)
{
    return e.path + "@" + QString::number(e.modified.toSecsSinceEpoch());
}
qreal measure(const QString &path, bool video)
{
    QSize s;
    if (video) {
        s = Thumbnailer::load(path).size(); // a miniatura já tem a proporção do vídeo
    } else {
        QImageReader r(path);
        s = r.size();
        if (r.transformation() & QImageIOHandler::TransformationRotate90)
            s.transpose();
    }
    if (s.width() <= 0 || s.height() <= 0)
        return video ? 16.0 / 9 : 1;
    return qBound(0.3, qreal(s.width()) / s.height(), 4.0); // panorama ou print comprido não toma a tela
}
}

PhotoRows::PhotoRows(QObject *parent) : QAbstractListModel(parent)
{
    m_later.setSingleShot(true);
    m_later.setInterval(0);
    connect(&m_later, &QTimer::timeout, this, &PhotoRows::update);
    connect(this, &PhotoRows::layoutWanted, this, [this] { m_later.start(); });
}

void PhotoRows::setSource(FileModel *m)
{
    if (m == m_source)
        return;
    if (m_source)
        m_source->disconnect(this);
    m_source = m;
    if (m)
        connect(m, &FileModel::entriesChanged, this, [this] { m_later.start(); });
    emit sourceChanged();
    m_later.start();
}

QHash<int, QByteArray> PhotoRows::roleNames() const
{
    return {{TitleRole, "title"}, {CellsRole, "cells"}, {HeightRole, "rowHeight"}};
}

QVariant PhotoRows::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size() || !m_source)
        return {};
    const auto &r = m_rows.at(index.row());
    if (role == TitleRole)
        return r.title;
    if (role == HeightRole)
        return r.height;
    if (role != CellsRole)
        return {};
    QVariantList out;
    for (const auto &c : r.cells)
        if (c.entry < m_source->entries().size())
            out.append(QVariantMap{{"entry", RowModel::entryToMap(m_source->entries().at(c.entry), c.entry)}, {"x", c.x}, {"width", c.width}});
    return out;
}

void PhotoRows::update()
{
    const auto gen = ++m_generation;
    if (!m_active || !m_source) {
        if (!m_rows.isEmpty()) {
            beginResetModel();
            m_rows.clear();
            endResetModel();
        }
        m_count = 0;
        m_measuring = false;
        emit laidOut();
        return;
    }
    struct Todo { QString key, path; bool video; };
    QList<Todo> todo;
    for (const auto &e : m_source->entries())
        if (isPhoto(e) && !m_aspect.contains(keyOf(e)))
            todo.append({keyOf(e), e.path, e.mime.startsWith("video/")});
    if (todo.isEmpty()) {
        m_measuring = false;
        layout();
        return;
    }
    m_measuring = true;
    emit laidOut();
    auto *watcher = new QFutureWatcher<QHash<QString, qreal>>(this);
    connect(watcher, &QFutureWatcher<QHash<QString, qreal>>::finished, this, [this, watcher, gen] {
        watcher->deleteLater();
        m_aspect.insert(watcher->result());
        if (gen == m_generation) {
            m_measuring = false;
            layout();
        }
    });
    watcher->setFuture(QtConcurrent::run([todo] {
        QHash<QString, qreal> out;
        for (const auto &t : todo)
            out.insert(t.key, measure(t.path, t.video));
        return out;
    }));
}

void PhotoRows::layout()
{
    const auto &entries = m_source->entries();
    QList<int> photos;
    for (int i = 0; i < entries.size(); ++i)
        if (isPhoto(entries.at(i)))
            photos.append(i);
    std::stable_sort(photos.begin(), photos.end(), [&](int a, int b) { return entries.at(a).modified > entries.at(b).modified; });

    QList<Row> rows;
    const qreal full = qMax(100.0, m_width);
    qsizetype i = 0;
    while (i < photos.size()) {
        const auto month = entries.at(photos.at(i)).modified.date();
        auto title = QLocale(QLocale::Portuguese, QLocale::Brazil).toString(month, "MMMM 'de' yyyy");
        title[0] = title.at(0).toUpper();
        rows.append({title, {}, 0});
        const auto sameMonth = [&](qsizetype k) {
            const auto d = entries.at(photos.at(k)).modified.date();
            return d.year() == month.year() && d.month() == month.month();
        };
        while (i < photos.size() && sameMonth(i)) {
            // junta fotos até passar da largura e então encolhe a linha para caber exatamente
            qreal sum = 0;
            qsizetype end = i;
            while (end < photos.size() && sameMonth(end) && sum * m_rowHeight + (end - i) * kGap < full)
                sum += m_aspect.value(keyOf(entries.at(photos.at(end++))), 1);
            const auto n = end - i;
            const qreal height = qMin(m_rowHeight, (full - (n - 1) * kGap) / sum); // a última não estica
            Row row{{}, {}, height};
            qreal x = 0;
            for (; i < end; ++i) {
                const qreal w = m_aspect.value(keyOf(entries.at(photos.at(i))), 1) * height;
                row.cells.append({photos.at(i), x, w});
                x += w + kGap;
            }
            rows.append(row);
        }
    }
    m_count = int(photos.size());

    // mesma quantidade de linhas (algo mudou na pasta ou na largura): não volta ao topo
    if (rows.size() == m_rows.size() && !rows.isEmpty()) {
        m_rows = rows;
        emit dataChanged(index(0), index(int(m_rows.size()) - 1));
    } else {
        beginResetModel();
        m_rows = rows;
        endResetModel();
    }
    emit laidOut();
}

int PhotoRows::rowOf(int entry) const
{
    for (int r = 0; r < m_rows.size(); ++r)
        for (const auto &c : m_rows.at(r).cells)
            if (c.entry == entry)
                return r;
    return -1;
}

int PhotoRows::ordinal(int entry) const
{
    int n = 0;
    for (const auto &r : m_rows)
        for (const auto &c : r.cells) {
            ++n;
            if (c.entry == entry)
                return n;
        }
    return 0;
}

int PhotoRows::neighbor(int entry, int dx, int dy) const
{
    const int row = rowOf(entry);
    if (row < 0) { // nada escolhido ainda: a primeira foto
        for (const auto &r : m_rows)
            if (!r.cells.isEmpty())
                return r.cells.first().entry;
        return -1;
    }
    const auto &cells = m_rows.at(row).cells;
    const auto at = std::find_if(cells.begin(), cells.end(), [&](const Cell &c) { return c.entry == entry; });
    if (dx != 0) {
        const auto next = at - cells.begin() + dx;
        if (next >= 0 && next < cells.size())
            return cells.at(next).entry;
    }
    const int step = (dx != 0 ? dx : dy) > 0 ? 1 : -1;
    for (int r = row + step; r >= 0 && r < m_rows.size(); r += step) {
        const auto &other = m_rows.at(r).cells;
        if (other.isEmpty())
            continue;
        if (dx != 0)
            return dx > 0 ? other.first().entry : other.last().entry;
        const qreal middle = at->x + at->width / 2; // a que está embaixo (ou em cima) do meio desta
        return std::min_element(other.begin(), other.end(), [&](const Cell &a, const Cell &b) {
                   return qAbs(a.x + a.width / 2 - middle) < qAbs(b.x + b.width / 2 - middle);
               })->entry;
    }
    return -1;
}
