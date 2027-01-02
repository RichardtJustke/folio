#include "FileIndex.h"

#include <QDataStream>
#include <QFile>
#include <QHash>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <cstring>
#include <future>

#include <dirent.h>
#include <sys/stat.h>

namespace {
constexpr quint32 kMagic = 0x464f4c49; // "FOLI"
constexpr quint32 kVersion = 1;

// pontos de montagem de rede ou nuvem: varrer ali seria lento e poderia travar
QSet<QByteArray> remoteMounts()
{
    QSet<QByteArray> out;
    QFile f(QStringLiteral("/proc/self/mounts"));
    if (!f.open(QIODevice::ReadOnly))
        return out;
    for (const auto &line : f.readAll().split('\n')) {
        const auto cols = line.split(' ');
        if (cols.size() < 3)
            continue;
        const auto &type = cols.at(2);
        if (!type.startsWith("fuse.") && !type.startsWith("nfs") && type != "cifs" && type != "smb3" && type != "davfs")
            continue;
        QByteArray path; // espaços vêm como \040
        const auto &raw = cols.at(1);
        for (qsizetype i = 0; i < raw.size(); ++i) {
            if (raw.at(i) == '\\' && i + 3 < raw.size()) {
                path += char(raw.mid(i + 1, 3).toInt(nullptr, 8));
                i += 3;
            } else {
                path += raw.at(i);
            }
        }
        out.insert(path);
    }
    return out;
}

const QHash<QString, QString> &kinds()
{
    static const QHash<QString, QString> map = [] {
        QHash<QString, QString> m;
        const auto add = [&m](const QString &kind, const char *exts) {
            for (const auto &e : QString::fromLatin1(exts).split(' '))
                m.insert(e, kind);
        };
        add("image", "png jpg jpeg webp gif bmp svg svgz avif heic heif jxl tif tiff ico xcf psd kra raw cr2 nef arw dng");
        add("video", "mp4 mkv webm mov avi m4v mpg mpeg wmv flv ogv 3gp");
        add("audio", "mp3 flac ogg opus wav m4a aac wma aiff mid midi");
        add("doc", "pdf doc docx odt rtf txt md xls xlsx ods csv ppt pptx odp epub mobi tex");
        add("code", "c h cpp hpp cc rs go py js ts jsx tsx java kt swift rb php lua sh bash zsh fish html css scss json yaml yml toml xml qml sql dart vue svelte");
        add("archive", "zip rar 7z tar gz tgz xz bz2 zst iso deb rpm apk");
        return m;
    }();
    return map;
}
}

QString FileIndex::fold(const QString &s)
{
    QString out(s.size(), Qt::Uninitialized);
    for (qsizetype i = 0; i < s.size(); ++i) {
        QChar c = s.at(i);
        if (c.unicode() >= 0x80) {
            const auto d = c.decomposition();
            if (!d.isEmpty() && c.decompositionTag() == QChar::Canonical)
                c = d.at(0);
        }
        out[i] = c.toLower();
    }
    return out;
}

QStringList FileIndex::terms(const QString &query)
{
    return fold(query).split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

bool FileIndex::matchesKind(const QString &name, bool isDir, const QString &kind)
{
    if (kind.isEmpty())
        return true;
    if (isDir || kind == QLatin1String("dir"))
        return isDir && kind == QLatin1String("dir");
    const auto dot = name.lastIndexOf(QLatin1Char('.'));
    return dot > 0 && kinds().value(name.mid(dot + 1).toLower()) == kind;
}

QString FileIndex::highlight(const QString &name, const QString &query)
{
    const auto folded = fold(name);
    QList<bool> on(name.size(), false);
    for (const auto &t : terms(query))
        for (auto at = folded.indexOf(t); at >= 0; at = folded.indexOf(t, at + t.size()))
            std::fill_n(on.begin() + at, t.size(), true);
    QString out;
    bool open = false;
    for (qsizetype i = 0; i < name.size(); ++i) {
        if (on.at(i) != open) {
            open = on.at(i);
            out += open ? QLatin1String("<b>") : QLatin1String("</b>");
        }
        const auto c = name.at(i);
        out += c == '<' ? QStringLiteral("&lt;") : c == '>' ? QStringLiteral("&gt;") : c == '&' ? QStringLiteral("&amp;") : QString(c);
    }
    return open ? out + QLatin1String("</b>") : out;
}

quint32 FileIndex::addText(const QByteArray &s)
{
    const auto at = quint32(m_text.size());
    m_text.append(s.constData(), s.size() + 1); // com o \0
    return at;
}

QByteArray FileIndex::pathOf(quint32 i) const
{
    QList<quint32> chain;
    for (; i != 0; i = m_items[i].parent)
        chain.append(i);
    QByteArray out = m_root;
    for (auto it = chain.crbegin(); it != chain.crend(); ++it) {
        if (!out.endsWith('/'))
            out += '/';
        out += m_text.constData() + m_items[*it].name;
    }
    return out;
}

FileIndex::Ptr FileIndex::build(const QString &root)
{
    auto idx = std::make_shared<FileIndex>();
    idx->m_root = QFile::encodeName(root);
    const auto skip = remoteMounts();
    const auto none = idx->addText({});
    idx->m_items.push_back({none, none, 0, 1});

    // pilha de pastas por visitar: [índice, caminho]
    std::vector<std::pair<quint32, QByteArray>> todo{{0, idx->m_root}};
    while (!todo.empty()) {
        const auto [parent, path] = std::move(todo.back());
        todo.pop_back();
        DIR *d = opendir(path.constData());
        if (!d)
            continue;
        while (const dirent *e = readdir(d)) {
            if (e->d_name[0] == '.')
                continue;
            const QByteArray name(e->d_name);
            bool isDir = e->d_type == DT_DIR;
            if (e->d_type == DT_UNKNOWN) {
                struct stat st;
                isDir = lstat((path + '/' + name).constData(), &st) == 0 && S_ISDIR(st.st_mode);
            }
            const auto at = idx->addText(name);
            const auto folded = fold(QFile::decodeName(name)).toUtf8();
            const auto foldedAt = folded == name ? at : idx->addText(folded);
            idx->m_items.push_back({at, foldedAt, parent, isDir ? 1u : 0u});
            if (isDir && name != "node_modules") {
                auto child = path.endsWith('/') ? path + name : path + '/' + name;
                if (!skip.contains(child))
                    todo.emplace_back(quint32(idx->m_items.size() - 1), std::move(child));
            }
        }
        closedir(d);
    }
    idx->m_items.shrink_to_fit();
    idx->m_text.squeeze();
    return idx;
}

bool FileIndex::save(const QString &file) const
{
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner); // nomes dos arquivos do usuário: só ele lê
    QDataStream s(&f);
    s << kMagic << kVersion << m_root << quint32(m_items.size());
    s.writeRawData(reinterpret_cast<const char *>(m_items.data()), qint64(m_items.size() * sizeof(Item)));
    s << m_text;
    return s.status() == QDataStream::Ok && f.commit();
}

FileIndex::Ptr FileIndex::load(const QString &file, const QString &root)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QDataStream s(&f);
    quint32 magic = 0, version = 0, count = 0;
    auto idx = std::make_shared<FileIndex>();
    s >> magic >> version;
    if (magic != kMagic || version != kVersion)
        return {};
    s >> idx->m_root >> count;
    if (s.status() != QDataStream::Ok || count == 0 || idx->m_root != QFile::encodeName(root)
        || qint64(count) * qint64(sizeof(Item)) > f.size())
        return {};
    idx->m_items.resize(count);
    const auto bytes = qint64(count * sizeof(Item));
    if (s.readRawData(reinterpret_cast<char *>(idx->m_items.data()), bytes) != bytes)
        return {};
    s >> idx->m_text;
    if (s.status() != QDataStream::Ok || !idx->m_text.endsWith('\0'))
        return {};
    // arquivo estragado não pode levar a leitura fora da memória nem a pastas em círculo
    const auto size = quint32(idx->m_text.size());
    for (quint32 i = 0; i < count; ++i) {
        const auto &it = idx->m_items[i];
        if (it.name >= size || it.folded >= size || (i == 0 ? it.parent != 0 : it.parent >= i))
            return {};
    }
    return idx;
}

FileIndex::Result FileIndex::search(const QString &query, const Filter &filter, int limit,
                                    const QStringList &boost, const Cancel &cancel) const
{
    QList<QByteArray> words;
    for (const auto &t : terms(query))
        words.append(t.toUtf8());
    const auto stopped = [&cancel] { return cancel && *cancel; };
    const QSet<QString> recent(boost.begin(), boost.end());

    struct Match { int score; quint32 item; };
    std::vector<Match> found;
    for (quint32 i = 1; i < m_items.size(); ++i) {
        if (i % 4096 == 0 && stopped())
            return {};
        const auto &it = m_items[i];
        const char *name = m_text.constData() + it.folded;
        int score = 0, missing = 0;
        for (const auto &w : words) {
            const char *at = std::strstr(name, w.constData());
            if (!at) {
                ++missing;
                continue;
            }
            const char end = at[w.size()];
            const auto prev = at > name ? uchar(at[-1]) : 0;
            if (at == name)
                score += end == '\0' || end == '.' ? 1000 : 600; // nome inteiro, ou começo dele
            else if (prev < 0x80 && !std::isalnum(prev))
                score += 400; // começo de palavra
            else
                score += 200;
        }
        if (!words.isEmpty() && missing == words.size())
            continue;
        if (!filter.kind.isEmpty() && !matchesKind(QString::fromUtf8(m_text.constData() + it.name), it.isDir, filter.kind))
            continue;
        if (missing > 0) { // as palavras que faltam podem estar nas pastas acima ("projeto nota")
            int left = 0;
            for (const auto &w : words) {
                bool inPath = std::strstr(name, w.constData());
                for (quint32 p = it.parent; !inPath && p != 0; p = m_items[p].parent)
                    inPath = std::strstr(m_text.constData() + m_items[p].folded, w.constData());
                left += inPath ? 0 : 1;
            }
            if (left > 0)
                continue;
        }
        int depth = 0;
        for (quint32 p = it.parent; p != 0; p = m_items[p].parent)
            ++depth;
        score += (it.isDir ? 20 : 0) - depth * 8 - int(std::strlen(name));
        found.push_back({score, i});
    }

    if (!recent.isEmpty()) {
        QSet<QByteArray> tails; // compara o nome antes de montar o caminho inteiro
        for (const auto &p : recent)
            tails.insert(QFile::encodeName(p.section('/', -1)));
        for (auto &m : found)
            if (tails.contains(QByteArray(m_text.constData() + m_items[m.item].name))
                && recent.contains(QFile::decodeName(pathOf(m.item))))
                m.score += 300;
    }

    Result out;
    const auto since = filter.days > 0 ? QDateTime::currentSecsSinceEpoch() - qint64(filter.days) * 86400 : 0;
    const auto describe = [&](quint32 i, Hit &h) {
        const auto path = pathOf(i);
        struct stat st;
        if (lstat(path.constData(), &st) != 0)
            return false; // apagado depois do índice
        h = {QFile::decodeName(path), m_items[i].isDir != 0, qint64(st.st_size), QDateTime::fromSecsSinceEpoch(st.st_mtim.tv_sec)};
        if (filter.minSize > 0 && (h.isDir || h.size < filter.minSize))
            return false;
        return since == 0 || st.st_mtim.tv_sec >= since;
    };

    if (words.isEmpty() || filter.needsStat()) {
        // sem texto não há nota: maiores ou mais novos primeiro. Tamanho e data pedem olhar cada arquivo
        // (em paralelo: o tempo é quase todo espera do disco)
        const size_t part = found.size() / 4 + 1;
        std::vector<std::future<QList<QPair<int, Hit>>>> jobs;
        for (size_t from = 0; from < found.size(); from += part)
            jobs.push_back(std::async(found.size() > 2000 ? std::launch::async : std::launch::deferred, [&, from] {
                QList<QPair<int, Hit>> some;
                for (size_t i = from; i < std::min(from + part, found.size()); ++i) {
                    if (i % 512 == 0 && stopped())
                        break;
                    Hit h;
                    if (describe(found[i].item, h))
                        some.append({found[i].score, h});
                }
                return some;
            }));
        QList<QPair<int, Hit>> hits;
        for (auto &j : jobs)
            hits += j.get();
        if (stopped())
            return {};
        out.total = int(hits.size());
        const auto keep = std::min<qsizetype>(limit, hits.size());
        std::partial_sort(hits.begin(), hits.begin() + keep, hits.end(), [&](const auto &a, const auto &b) {
            if (!words.isEmpty() && a.first != b.first)
                return a.first > b.first;
            return filter.minSize > 0 ? a.second.size > b.second.size : a.second.modified > b.second.modified;
        });
        for (qsizetype i = 0; i < keep; ++i)
            out.hits.append(hits.at(i).second);
        return out;
    }

    out.total = int(found.size());
    const auto better = [this](const Match &a, const Match &b) { // empate: ordem alfabética
        return a.score != b.score ? a.score > b.score
             : std::strcmp(m_text.constData() + m_items[a.item].folded, m_text.constData() + m_items[b.item].folded) < 0;
    };
    // folga para os que já não existem
    const auto keep = std::min<size_t>(size_t(limit) * 2, found.size());
    std::partial_sort(found.begin(), found.begin() + qsizetype(keep), found.end(), better);
    for (size_t i = 0; i < keep && out.hits.size() < limit; ++i) {
        Hit h;
        if (describe(found[i].item, h))
            out.hits.append(h);
        else
            --out.total;
    }
    return out;
}
