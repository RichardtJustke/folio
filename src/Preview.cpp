#include "Preview.h"

#include <QColor>
#include <QDate>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHash>
#include <QImageReader>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QSyntaxHighlighter>
#include <QTextDocument>
#include <QXmlStreamReader>
#include <QtConcurrent>

namespace {
constexpr qint64 kMaxText = 512 * 1024;
constexpr qint64 kMaxXml = 8 * 1024 * 1024; // um .docx pequeno pode descompactar em gigabytes
constexpr int kMaxRows = 200;
constexpr int kMaxCols = 30;

const QSet<QString> &words(const char *list)
{
    static QHash<const char *, QSet<QString>> cache;
    auto &set = cache[list];
    if (set.isEmpty()) {
        const auto parts = QString::fromLatin1(list).split(' ');
        set = QSet<QString>(parts.begin(), parts.end());
    }
    return set;
}

QString suffixOf(const QString &name)
{
    const auto lower = name.toLower();
    if (lower == "makefile" || lower == "dockerfile" || lower == "cmakelists.txt" || lower == "pkgbuild")
        return QStringLiteral("sh");
    const auto dot = lower.lastIndexOf('.');
    return dot < 0 ? QString() : lower.mid(dot + 1);
}

// um arquivo de dentro do .docx/.xlsx/.odt (que são .zip)
QByteArray member(const QString &archive, const QString &name)
{
    QProcess p;
    if (!QStandardPaths::findExecutable("bsdtar").isEmpty())
        p.start("bsdtar", {"-xOf", archive, name});
    else
        p.start("unzip", {"-p", archive, name});
    QByteArray out;
    while (out.size() < kMaxXml && p.waitForReadyRead(5000))
        out += p.readAllStandardOutput();
    if (p.state() != QProcess::NotRunning)
        p.kill();
    p.waitForFinished(1000);
    out += p.readAllStandardOutput();
    return out.left(kMaxXml);
}

QString textOf(QXmlStreamReader &xml)
{
    return xml.readElementText(QXmlStreamReader::IncludeChildElements);
}

QString docx(const QString &path)
{
    QXmlStreamReader xml(member(path, "word/document.xml"));
    QString out, para, style;
    bool bold = false, italic = false, list = false;
    while (!xml.atEnd() && out.size() < kMaxText) {
        xml.readNext();
        const auto n = xml.name();
        if (xml.isStartElement()) {
            const auto val = xml.attributes().value("w:val");
            const bool off = val == QLatin1String("0") || val == QLatin1String("false") || val == QLatin1String("none");
            if (n == QLatin1String("p")) { para.clear(); style.clear(); list = false; }
            else if (n == QLatin1String("pStyle")) style = val.toString();
            else if (n == QLatin1String("numPr")) list = true;
            else if (n == QLatin1String("r")) bold = italic = false;
            else if (n == QLatin1String("b")) bold = !off;
            else if (n == QLatin1String("i")) italic = !off;
            else if (n == QLatin1String("tab")) para += QLatin1String("&nbsp;&nbsp;&nbsp;&nbsp;");
            else if (n == QLatin1String("br")) para += QLatin1String("<br>");
            else if (n == QLatin1String("tbl")) out += QLatin1String("<table border='1' cellspacing='0' cellpadding='4'>");
            else if (n == QLatin1String("tr")) out += QLatin1String("<tr>");
            else if (n == QLatin1String("tc")) out += QLatin1String("<td>");
            else if (n == QLatin1String("t")) {
                auto t = textOf(xml).toHtmlEscaped();
                if (bold) t = "<b>" + t + "</b>";
                if (italic) t = "<i>" + t + "</i>";
                para += t;
            }
        } else if (xml.isEndElement()) {
            if (n == QLatin1String("p")) {
                static const QRegularExpression heading("(?:heading|t[ií]tulo|ttulo)\\s*(\\d)?", QRegularExpression::CaseInsensitiveOption);
                const auto m = heading.match(style);
                const auto level = m.captured(1).isEmpty() ? 1 : qBound(1, m.captured(1).toInt(), 4);
                out += m.hasMatch() || style == QLatin1String("Title") ? QStringLiteral("<h%1>%2</h%1>").arg(level).arg(para)
                     : list ? "<p style='margin-left:18px'>• " + para + "</p>" : "<p>" + para + "</p>";
            }
            else if (n == QLatin1String("tbl")) out += QLatin1String("</table>");
            else if (n == QLatin1String("tr")) out += QLatin1String("</tr>");
            else if (n == QLatin1String("tc")) out += QLatin1String("</td>");
        }
    }
    return out;
}

// OpenDocument (texto, apresentação): parágrafos e títulos
QString odf(const QString &path)
{
    QXmlStreamReader xml(member(path, "content.xml"));
    QString out;
    while (!xml.atEnd() && out.size() < kMaxText) {
        xml.readNext();
        if (!xml.isStartElement())
            continue;
        if (xml.name() == QLatin1String("h"))
            out += "<h2>" + textOf(xml).toHtmlEscaped() + "</h2>";
        else if (xml.name() == QLatin1String("p"))
            out += "<p>" + textOf(xml).toHtmlEscaped() + "</p>";
    }
    return out;
}

QString pptx(const QString &path)
{
    QString out;
    for (int i = 1; i <= 60; ++i) {
        const auto data = member(path, QStringLiteral("ppt/slides/slide%1.xml").arg(i));
        if (data.isEmpty())
            break;
        out += QStringLiteral("<h3>Slide %1</h3>").arg(i);
        QXmlStreamReader xml(data);
        QString para;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement() && xml.name() == QLatin1String("t"))
                para += textOf(xml).toHtmlEscaped();
            else if (xml.isEndElement() && xml.name() == QLatin1String("p") && !para.isEmpty()) {
                out += "<p>" + para + "</p>";
                para.clear();
            }
        }
    }
    return out;
}

using Table = QList<QStringList>;

QString toHtml(const Table &rows)
{
    QString out = QStringLiteral("<table border='1' cellspacing='0' cellpadding='4'>");
    for (qsizetype r = 0; r < rows.size(); ++r) {
        out += QLatin1String("<tr>");
        for (const auto &c : rows.at(r))
            out += (r == 0 ? "<th align='left'>" : "<td>") + c.left(300).toHtmlEscaped() + (r == 0 ? "</th>" : "</td>");
        out += QLatin1String("</tr>");
    }
    return out + QLatin1String("</table>");
}

Table ods(const QString &path)
{
    QXmlStreamReader xml(member(path, "content.xml"));
    Table rows;
    while (!xml.atEnd() && rows.size() < kMaxRows) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == QLatin1String("table-row"))
            rows.append(QStringList());
        else if (xml.isStartElement() && xml.name() == QLatin1String("table-cell") && !rows.isEmpty()) {
            const int times = qBound(1, xml.attributes().value("table:number-columns-repeated").toInt(), kMaxCols);
            const auto t = textOf(xml);
            for (int i = 0; i < times && rows.last().size() < kMaxCols; ++i)
                rows.last().append(t);
        } else if (xml.isEndElement() && xml.name() == QLatin1String("table")) {
            break; // só a primeira planilha
        }
    }
    return rows;
}

Table xlsx(const QString &path)
{
    QStringList shared;
    {
        QXmlStreamReader xml(member(path, "xl/sharedStrings.xml"));
        QString text;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement() && xml.name() == QLatin1String("si"))
                text.clear();
            else if (xml.isStartElement() && xml.name() == QLatin1String("t"))
                text += textOf(xml);
            else if (xml.isEndElement() && xml.name() == QLatin1String("si"))
                shared.append(text);
        }
    }
    // datas são números com um formato de data: descobre quais estilos são assim
    QList<bool> dateStyle;
    {
        QXmlStreamReader xml(member(path, "xl/styles.xml"));
        QSet<int> custom;
        bool xfs = false;
        static const QRegularExpression quoted("\"[^\"]*\"|\\[[^\\]]*\\]");
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.name() == QLatin1String("cellXfs"))
                xfs = xml.isStartElement();
            if (!xml.isStartElement())
                continue;
            const auto id = xml.attributes().value("numFmtId").toInt();
            if (xml.name() == QLatin1String("numFmt")) {
                const auto code = xml.attributes().value("formatCode").toString().remove(quoted).toLower();
                if (code.contains('y') || code.contains('d'))
                    custom.insert(id);
            } else if (xfs && xml.name() == QLatin1String("xf")) {
                dateStyle.append((id >= 14 && id <= 17) || id == 22 || custom.contains(id));
            }
        }
    }
    QXmlStreamReader xml(member(path, "xl/worksheets/sheet1.xml"));
    Table rows;
    QString type;
    int col = 0, style = 0;
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement())
            continue;
        if (xml.name() == QLatin1String("row")) {
            if (rows.size() >= kMaxRows)
                break;
            rows.append(QStringList());
        } else if (xml.name() == QLatin1String("c")) {
            type = xml.attributes().value("t").toString();
            style = xml.attributes().value("s").toInt();
            col = 0;
            for (const QChar c : xml.attributes().value("r")) { // "BC12" → coluna 55
                if (!c.isLetter() || col > 1000)
                    break;
                col = col * 26 + (c.toUpper().unicode() - 'A' + 1);
            }
        } else if ((xml.name() == QLatin1String("v") || xml.name() == QLatin1String("t")) && !rows.isEmpty()) {
            auto t = textOf(xml);
            if (type == QLatin1String("s"))
                t = shared.value(t.toInt());
            else if (type == QLatin1String("b"))
                t = t == "1" ? QStringLiteral("Verdadeiro") : QStringLiteral("Falso");
            else if (type.isEmpty() && dateStyle.value(style) && t.toDouble() > 0)
                t = QDate(1899, 12, 30).addDays(qint64(t.toDouble())).toString("dd/MM/yyyy");
            auto &row = rows.last();
            if (col < 1 || col > kMaxCols)
                continue;
            while (row.size() < col)
                row.append(QString());
            row[col - 1] = t;
        }
    }
    return rows;
}

Table csv(const QString &text, QChar forced)
{
    QChar sep = forced;
    if (sep.isNull()) { // o separador mais comum na primeira linha
        const auto first = text.section('\n', 0, 0);
        sep = first.count(';') > first.count(',') ? ';' : ',';
    }
    Table rows{{}};
    QString cell;
    bool quoted = false;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const auto c = text.at(i);
        if (quoted) {
            if (c == '"' && i + 1 < text.size() && text.at(i + 1) == '"') { cell += c; ++i; }
            else if (c == '"') quoted = false;
            else cell += c;
        } else if (c == '"') {
            quoted = true;
        } else if (c == sep || c == '\n') {
            if (rows.last().size() < kMaxCols)
                rows.last().append(cell);
            cell.clear();
            if (c == '\n') {
                if (rows.size() >= kMaxRows)
                    return rows;
                rows.append(QStringList());
            }
        } else if (c != '\r') {
            cell += c;
        }
    }
    if (!cell.isEmpty())
        rows.last().append(cell);
    if (rows.last().isEmpty())
        rows.removeLast();
    return rows;
}
}

QString Preview::kindOf(const QString &name, const QString &mime)
{
    const auto s = suffixOf(name);
    if (s == "pdf" || mime == "application/pdf")
        return QStringLiteral("pdf");
    if (s == "md" || s == "markdown")
        return QStringLiteral("markdown");
    if (words("docx odt pptx odp").contains(s) && s != "")
        return QStringLiteral("office");
    if (words("csv tsv xlsx ods").contains(s))
        return QStringLiteral("table");
    if (words("ttf otf woff woff2").contains(s))
        return QStringLiteral("font");
    if (mime.startsWith("image/"))
        return QStringLiteral("image");
    if (words("c h cpp hpp cc rs go py js mjs cjs ts jsx tsx java kt swift cs rb php lua pl r sh bash zsh fish html htm css scss "
              "json yaml yml toml ini conf desktop service xml qml sql dart vue svelte cmake diff patch").contains(s))
        return QStringLiteral("code");
    return mime.startsWith("text/") ? QStringLiteral("text") : QString();
}

// Abrir um .md não pode avisar servidor nenhum: só imagens de arquivos ao lado dele continuam
QString Preview::markdownWithoutRemoteImages(QString md)
{
    static const QRegularExpression html("<(?:img|link)\\b[^>]*>|<[a-z][a-z0-9]*\\s[^>]*\\b(?:src|background|style)\\b[^>]*>",
                                         QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression remote("!(?=\\[)(?!\\[[^\\]]*\\]\\(\\s*(?!<?\\s*(?:[a-zA-Z][a-zA-Z0-9+.-]*:|//))[^)]+\\))");
    return md.remove(html).remove(remote);
}

Preview::Content Preview::read(const QString &path, const QString &kind)
{
    if (kind == "image") {
        QImageReader r(path);
        auto s = r.size();
        if (r.transformation() & QImageIOHandler::TransformationRotate90)
            s.transpose();
        return {{}, {}, s.isValid() ? QStringLiteral("%1 × %2").arg(s.width()).arg(s.height()) : QString()};
    }
    const auto suffix = suffixOf(QFileInfo(path).fileName());
    const auto rowsInfo = [](const Table &t) {
        return t.size() >= kMaxRows ? QStringLiteral("primeiras %1 linhas").arg(kMaxRows)
                                    : t.size() == 1 ? QStringLiteral("1 linha") : QStringLiteral("%1 linhas").arg(t.size());
    };
    if (kind == "office") {
        const auto html = suffix == "docx" ? docx(path) : suffix == "pptx" ? pptx(path) : odf(path);
        return html.isEmpty() ? Content{} : Content{QStringLiteral("html"), html, {}};
    }
    if (suffix == "xlsx" || suffix == "ods") {
        const auto rows = suffix == "xlsx" ? xlsx(path) : ods(path);
        return rows.isEmpty() ? Content{} : Content{QStringLiteral("html"), toHtml(rows), rowsInfo(rows)};
    }

    const QFileInfo fi(path);
    QFile f(path);
    if (!fi.isFile() || !f.open(QIODevice::ReadOnly)) // um FIFO travaria a leitura
        return {};
    const auto data = f.read(kMaxText);
    if (data.contains('\0'))
        return {QStringLiteral("plain"), QStringLiteral("(arquivo binário)"), {}};
    auto text = QString::fromUtf8(data);
    if (text.contains(QChar::ReplacementCharacter) && !data.contains("\xEF\xBF\xBD") && f.atEnd())
        text = QString::fromLatin1(data); // arquivo antigo em Latin-1
    if (kind == "table") {
        const auto rows = csv(text, suffix == "tsv" ? QChar('\t') : QChar());
        return {QStringLiteral("html"), toHtml(rows), rowsInfo(rows)};
    }
    const auto lines = text.count('\n') + (text.isEmpty() || text.endsWith('\n') ? 0 : 1);
    auto info = lines == 1 ? QStringLiteral("1 linha") : QStringLiteral("%1 linhas").arg(lines);
    if (!f.atEnd()) {
        text += QStringLiteral("\n…");
        info = QStringLiteral("começo do arquivo");
    }
    if (kind == "markdown")
        return {QStringLiteral("markdown"), markdownWithoutRemoteImages(text), info};
    return {kind == "code" ? QStringLiteral("code") : QStringLiteral("plain"), text, info};
}

PreviewDoc::PreviewDoc(QObject *parent) : QObject(parent)
{
    // caminho e tipo mudam juntos: lê uma vez só
    connect(this, &PreviewDoc::sourceChanged, this, [this] {
        if (m_queued)
            return;
        m_queued = true;
        QMetaObject::invokeMethod(this, &PreviewDoc::load, Qt::QueuedConnection);
    });
}

void PreviewDoc::load()
{
    m_queued = false;
    const auto gen = ++m_generation;
    if (m_path.isEmpty() || m_kind.isEmpty() || m_kind == "pdf" || m_kind == "font") {
        m_loading = false;
        m_content = {};
        emit loaded();
        return;
    }
    m_loading = true;
    emit loaded();
    auto *watcher = new QFutureWatcher<Preview::Content>(this);
    connect(watcher, &QFutureWatcher<Preview::Content>::finished, this, [this, watcher, gen] {
        watcher->deleteLater();
        if (gen != m_generation)
            return;
        m_content = watcher->result();
        m_loading = false;
        emit loaded();
    });
    watcher->setFuture(QtConcurrent::run(Preview::read, m_path, m_kind));
}

// ── cores do código ──

class CodeHighlighter::Rules : public QSyntaxHighlighter
{
public:
    enum Family { None, CLike, Hash, Dash, Markup, Diff };
    enum State { Normal = 0, Comment = 1, Triple1 = 2, Triple2 = 3, Backtick = 4 };

    Rules(QTextDocument *doc, const QString &fileName, bool dark) : QSyntaxHighlighter(doc)
    {
        const auto s = suffixOf(fileName);
        m_python = s == "py";
        m_js = words("js mjs cjs ts jsx tsx vue svelte qml go dart").contains(s);
        m_family = words("html htm xml svg vue svelte").contains(s) ? Markup
                 : words("diff patch").contains(s) ? Diff
                 : words("sql lua").contains(s) ? Dash
                 : words("py rb sh bash zsh fish yaml yml toml ini conf desktop service cmake pl r").contains(s) ? Hash : CLike;
        const auto color = [](const char *c) { QTextCharFormat f; f.setForeground(QColor(QLatin1String(c))); return f; };
        m_keyword = color(dark ? "#ff7ab2" : "#9b2393");
        m_string = color(dark ? "#ff8170" : "#c41a16");
        m_comment = color(dark ? "#8a99a6" : "#5d6c79");
        m_number = color(dark ? "#d9c97c" : "#1c00cf");
        m_call = color(dark ? "#78c2b3" : "#326d74");
        m_add = color(dark ? "#7ee787" : "#116329");
    }

protected:
    void highlightBlock(const QString &t) override
    {
        setCurrentBlockState(Normal);
        if (t.size() > 5000) // arquivo minificado: uma linha gigante travaria a prévia
            return;
        if (m_family == Diff) {
            if (t.startsWith('+')) setFormat(0, int(t.size()), m_add);
            else if (t.startsWith('-')) setFormat(0, int(t.size()), m_string);
            else if (t.startsWith("@@")) setFormat(0, int(t.size()), m_keyword);
            return;
        }
        static const char *kWords =
            "abstract and any as async await auto bool boolean break case catch char class const constexpr continue def default del delete do "
            "double elif else end enum esac except export extends extern false final finally float fn for from func function go if impl import "
            "in include inline int interface is lambda let local long match mod module mut namespace new nil None not null nullptr operator or "
            "package pass private property protected pub public raise readonly required return self short signal signed sizeof static string "
            "struct super switch template then this throw throws trait true True False try type typedef typename typeof union unsigned use using "
            "var virtual void volatile when where while with yield fi done echo select from where insert update delete create table join on group "
            "order by values set SELECT FROM WHERE INSERT UPDATE DELETE CREATE TABLE JOIN ON GROUP ORDER BY VALUES SET AND OR NOT NULL INTO AS";
        const auto &keywords = words(kWords);
        const int n = int(t.size());
        int i = 0;
        // termina o que ficou aberto na linha anterior; devolve false se continua aberto
        const auto close = [&](const QString &mark, State state, const QTextCharFormat &f, int from) {
            const auto at = t.indexOf(mark, i);
            const int end = at < 0 ? n : int(at + mark.size());
            setFormat(from, end - from, f);
            i = end;
            if (at < 0)
                setCurrentBlockState(state);
            return at >= 0;
        };
        const auto endComment = m_family == Markup ? QStringLiteral("-->") : QStringLiteral("*/");
        switch (previousBlockState()) {
        case Comment: if (!close(endComment, Comment, m_comment, 0)) return; break;
        case Triple1: if (!close(QStringLiteral("\"\"\""), Triple1, m_string, 0)) return; break;
        case Triple2: if (!close(QStringLiteral("'''"), Triple2, m_string, 0)) return; break;
        case Backtick: if (!close(QStringLiteral("`"), Backtick, m_string, 0)) return; break;
        default: break;
        }
        const auto at = [&](const char *s) { return QStringView(t).mid(i).startsWith(QLatin1String(s)); };
        bool inTag = false;
        while (i < n) {
            const auto c = t.at(i);
            const int from = i;
            if (m_family == Markup) {
                if (at("<!--")) { i += 4; if (!close(endComment, Comment, m_comment, from)) return; continue; }
                if (c == '<') {
                    for (++i; i < n && (t.at(i).isLetterOrNumber() || QStringLiteral("/?!-:_").contains(t.at(i))); ++i) {}
                    setFormat(from, i - from, m_keyword);
                    inTag = true;
                    continue;
                }
                if (c == '>') { setFormat(i++, 1, m_keyword); inTag = false; continue; }
                if (!inTag) { ++i; continue; }
            } else {
                if (m_family == CLike && at("/*")) { i += 2; if (!close(endComment, Comment, m_comment, from)) return; continue; }
                const bool line = m_family == CLike ? at("//") : m_family == Dash ? at("--")
                                : c == '#' && (i == 0 || t.at(i - 1).isSpace());
                if (line) { setFormat(i, n - i, m_comment); return; }
                if (m_family == CLike && c == '#' && QStringView(t).left(i).trimmed().isEmpty()) { // #include
                    for (++i; i < n && t.at(i).isLetter(); ++i) {}
                    setFormat(from, i - from, m_keyword);
                    continue;
                }
                if (m_python && (at("\"\"\"") || at("'''"))) {
                    const bool dbl = c == '"';
                    i += 3;
                    if (!close(dbl ? QStringLiteral("\"\"\"") : QStringLiteral("'''"), dbl ? Triple1 : Triple2, m_string, from)) return;
                    continue;
                }
                if (c == '`' && m_js) { ++i; if (!close(QStringLiteral("`"), Backtick, m_string, from)) return; continue; }
            }
            if (c == '"' || c == '\'') {
                int j = i + 1;
                while (j < n && t.at(j) != c)
                    j += t.at(j) == '\\' ? 2 : 1;
                if (j >= n && c == '\'') { ++i; continue; } // apóstrofo solto ou tempo de vida do Rust
                i = qMin(n, j + 1);
                setFormat(from, i - from, m_string);
            } else if (c.isDigit()) {
                for (; i < n && (t.at(i).isLetterOrNumber() || t.at(i) == '.'); ++i) {}
                setFormat(from, i - from, m_number);
            } else if (c.isLetter() || c == '_' || c == '@' || c == '$') {
                for (++i; i < n && (t.at(i).isLetterOrNumber() || t.at(i) == '_'); ++i) {}
                if (m_family == Markup) setFormat(from, i - from, m_call);
                else if (keywords.contains(t.mid(from, i - from))) setFormat(from, i - from, m_keyword);
                else if (i < n && t.at(i) == '(') setFormat(from, i - from, m_call);
            } else {
                ++i;
            }
        }
    }

private:
    Family m_family = None;
    bool m_python = false, m_js = false;
    QTextCharFormat m_keyword, m_string, m_comment, m_number, m_call, m_add;
};

CodeHighlighter::CodeHighlighter(QObject *parent) : QObject(parent)
{
    connect(this, &CodeHighlighter::changed, this, &CodeHighlighter::apply);
}

void CodeHighlighter::setDocument(QQuickTextDocument *d)
{
    if (d == m_document)
        return;
    m_document = d;
    emit changed();
}

void CodeHighlighter::apply()
{
    delete m_rules;
    m_rules = nullptr;
    if (m_enabled && m_document && m_document->textDocument() && !m_fileName.isEmpty()) {
        m_rules = new Rules(m_document->textDocument(), m_fileName, m_dark);
        m_rules->QObject::setParent(this);
    }
}
