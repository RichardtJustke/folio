#include "DiskScan.h"

#include "Config.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QMimeDatabase>
#include <QPointer>
#include <QtConcurrent>

#include <algorithm>
#include <functional>

#include <dirent.h>
#include <sys/stat.h>

namespace {
constexpr int kBigFiles = 200;

struct Walker {
    DiskScan::Result out;
    std::shared_ptr<std::atomic_bool> cancel;
    std::function<void(int)> report;
    dev_t device = 0;
    int count = 0;

    // min-heap com os maiores arquivos vistos
    static bool bigger(const QPair<qint64, QString> &a, const QPair<qint64, QString> &b) { return a.first > b.first; }

    void keep(qint64 bytes, const QByteArray &path)
    {
        if (out.files.size() >= kBigFiles && bytes <= out.files.first().first)
            return;
        out.files.append({bytes, QFile::decodeName(path)});
        std::push_heap(out.files.begin(), out.files.end(), bigger);
        if (out.files.size() > kBigFiles) {
            std::pop_heap(out.files.begin(), out.files.end(), bigger);
            out.files.removeLast();
        }
    }

    qint64 walk(const QByteArray &dir)
    {
        qint64 sum = 0;
        DIR *d = opendir(dir.constData());
        if (!d)
            return 0;
        while (const dirent *e = readdir(d)) {
            if (*cancel)
                break;
            if (qstrcmp(e->d_name, ".") == 0 || qstrcmp(e->d_name, "..") == 0)
                continue;
            const QByteArray path = (dir.endsWith('/') ? dir : dir + '/') + e->d_name;
            struct stat st;
            if (lstat(path.constData(), &st) != 0)
                continue;
            if (++count % 4000 == 0)
                report(count);
            const qint64 bytes = qint64(st.st_blocks) * 512;
            if (S_ISDIR(st.st_mode)) {
                if (st.st_dev == device) // outro disco montado aqui dentro não conta
                    sum += bytes + walk(path);
            } else {
                sum += bytes;
                if (S_ISREG(st.st_mode))
                    keep(bytes, path);
            }
        }
        closedir(d);
        out.dirs.insert(QFile::decodeName(dir), sum);
        return sum;
    }
};

QString iconFor(const QFileInfo &fi)
{
    static const QMimeDatabase db;
    if (fi.isDir())
        return QStringLiteral("folder");
    const auto mime = db.mimeTypeForFile(fi, QMimeDatabase::MatchExtension);
    return mime.iconName() + "," + mime.genericIconName() + ",text-x-generic";
}

QVariantMap describe(const QFileInfo &fi, qint64 size)
{
    return {{"path", fi.absoluteFilePath()}, {"name", fi.fileName()},
            {"location", Config::contract(fi.absolutePath())}, {"isDir", fi.isDir() && !fi.isSymLink()},
            {"size", size}, {"icon", iconFor(fi)}};
}
}

DiskScan::DiskScan(QObject *parent) : QObject(parent), m_cancel(std::make_shared<std::atomic_bool>(false)) {}

DiskScan::~DiskScan()
{
    *m_cancel = true;
}

void DiskScan::cancel()
{
    *m_cancel = true;
    ++m_generation;
    if (m_scanning) {
        m_scanning = false;
        emit scanningChanged();
    }
}

void DiskScan::scan(const QString &rootIn)
{
    cancel();
    m_cancel = std::make_shared<std::atomic_bool>(false);
    const auto gen = m_generation;
    const auto root = QDir::cleanPath(rootIn);
    m_scanning = true;
    m_scanned = 0;
    emit scanningChanged();
    emit scannedChanged();

    QPointer<DiskScan> self(this);
    auto report = [self, gen](int n) {
        QMetaObject::invokeMethod(qApp, [self, gen, n] {
            if (self && self->m_generation == gen) {
                self->m_scanned = n;
                emit self->scannedChanged();
            }
        }, Qt::QueuedConnection);
    };

    auto *watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher, gen] {
        watcher->deleteLater();
        if (gen != m_generation)
            return;
        m_result = watcher->result();
        m_files.clear();
        for (const auto &[size, path] : std::as_const(m_result.files))
            m_files.append(describe(QFileInfo(path), size));
        m_scanning = false;
        ++m_revision;
        emit scanningChanged();
        emit resultChanged();
    });
    watcher->setFuture(QtConcurrent::run([root, report, cancel = m_cancel] {
        Walker w;
        w.cancel = cancel;
        w.report = report;
        w.out.root = root;
        const auto native = QFile::encodeName(root);
        struct stat st;
        if (stat(native.constData(), &st) == 0) {
            w.device = st.st_dev;
            w.out.total = w.walk(native);
        }
        std::sort(w.out.files.begin(), w.out.files.end(), Walker::bigger);
        return w.out;
    }));
}

QVariantList DiskScan::children(const QString &dir) const
{
    QList<QPair<qint64, QFileInfo>> items;
    const auto infos = QDir(dir).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::NoSort);
    for (const auto &fi : infos) {
        if (fi.isDir() && !fi.isSymLink()) {
            const auto it = m_result.dirs.constFind(fi.absoluteFilePath());
            if (it != m_result.dirs.constEnd()) // fora da medição: outro disco
                items.append({it.value(), fi});
            continue;
        }
        struct stat st;
        if (lstat(QFile::encodeName(fi.absoluteFilePath()).constData(), &st) == 0)
            items.append({qint64(st.st_blocks) * 512, fi});
    }
    std::sort(items.begin(), items.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    QVariantList out;
    for (const auto &[size, fi] : std::as_const(items)) {
        out.append(describe(fi, size));
        if (out.size() >= 200)
            break;
    }
    return out;
}

void DiskScan::forget(const QVariantList &items)
{
    bool changed = false;
    for (const auto &v : items) {
        const auto item = v.toMap();
        const auto path = item.value("path").toString();
        const QFileInfo fi(path);
        if (path.isEmpty() || fi.exists() || fi.isSymLink())
            continue; // ainda está lá (falhou ou foi cancelado)
        const auto size = item.value("size").toLongLong();
        auto dir = fi.absolutePath();
        while (m_result.dirs.contains(dir)) {
            m_result.dirs[dir] -= size;
            if (dir == m_result.root)
                break;
            dir = QFileInfo(dir).absolutePath();
        }
        m_result.total -= size;
        const auto inside = path + '/';
        m_result.dirs.removeIf([&](const auto &it) { return it.key() == path || it.key().startsWith(inside); });
        m_files.removeIf([&](const QVariant &f) {
            const auto p = f.toMap().value("path").toString();
            return p == path || p.startsWith(inside);
        });
        changed = true;
    }
    if (changed) {
        ++m_revision;
        emit resultChanged();
    }
}
