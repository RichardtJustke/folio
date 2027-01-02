// Leitura do conteúdo para a prévia: documentos, tabelas, Markdown e arquivos estranhos.
#include <QtTest>

#include <sys/stat.h>

#include "Preview.h"

class PreviewTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_tmp;

    QString put(const QString &rel, const QByteArray &data)
    {
        const auto p = m_tmp.filePath(rel);
        QDir().mkpath(QFileInfo(p).absolutePath());
        QFile f(p);
        if (f.open(QIODevice::WriteOnly))
            f.write(data);
        return p;
    }
    QString zip(const QString &name, const QList<QPair<QString, QByteArray>> &files)
    {
        const auto dir = name + ".d";
        QStringList names;
        for (const auto &[n, data] : files) {
            put(dir + "/" + n, data);
            names << n;
        }
        QProcess p;
        p.setWorkingDirectory(m_tmp.filePath(dir));
        p.start("bsdtar", QStringList{"-a", "-cf", m_tmp.filePath(name + ".zip")} + names);
        p.waitForFinished();
        QFile::rename(m_tmp.filePath(name + ".zip"), m_tmp.filePath(name));
        return m_tmp.filePath(name);
    }

private slots:
    void initTestCase()
    {
        if (QStandardPaths::findExecutable("bsdtar").isEmpty())
            QSKIP("precisa do bsdtar");
    }
    void kinds()
    {
        QCOMPARE(Preview::kindOf("a.PDF", ""), QString("pdf"));
        QCOMPARE(Preview::kindOf("LEIA.md", "text/markdown"), QString("markdown"));
        QCOMPARE(Preview::kindOf("a.rs", "text/rust"), QString("code"));
        QCOMPARE(Preview::kindOf("Makefile", "text/x-makefile"), QString("code"));
        QCOMPARE(Preview::kindOf("notas", "text/plain"), QString("text"));
        QCOMPARE(Preview::kindOf("programa", "application/x-executable"), QString());
    }
    void docxKeepsStructureAndEscapes()
    {
        const auto p = zip("a.docx", {{"word/document.xml",
            "<w:document xmlns:w='w'><w:body><w:p><w:pPr><w:pStyle w:val='Heading2'/></w:pPr><w:r><w:t>Meu título</w:t></w:r></w:p>"
            "<w:p><w:r><w:rPr><w:b/></w:rPr><w:t>forte</w:t></w:r><w:r><w:t> &lt;img src='http://x'&gt;</w:t></w:r></w:p></w:body></w:document>"}});
        const auto c = Preview::read(p, "office");
        QCOMPARE(c.format, QString("html"));
        QVERIFY2(c.text.contains("<h2>Meu título</h2>"), qPrintable(c.text));
        QVERIFY(c.text.contains("<b>forte</b>"));
        QVERIFY(!c.text.contains("<img"));
    }
    void xlsxStringsNumbersAndDates()
    {
        const auto p = zip("a.xlsx", {
            {"xl/sharedStrings.xml", "<sst><si><t>Nome</t></si><si><r><t>Ma</t></r><r><t>ria</t></r></si></sst>"},
            {"xl/styles.xml", "<styleSheet><numFmts><numFmt numFmtId='164' formatCode='dd/mm/yyyy'/></numFmts><cellXfs><xf numFmtId='0'/><xf numFmtId='164'/></cellXfs></styleSheet>"},
            {"xl/worksheets/sheet1.xml", "<worksheet><sheetData><row><c r='A1' t='s'><v>0</v></c><c r='C1'><v>3.5</v></c></row>"
                                         "<row><c r='A2' t='s'><v>1</v></c><c r='B2' s='1'><v>45292</v></c></row></sheetData></worksheet>"}});
        const auto c = Preview::read(p, "table");
        QVERIFY2(c.text.contains("<th align='left'>Nome</th><th align='left'></th><th align='left'>3.5</th>"), qPrintable(c.text));
        QVERIFY2(c.text.contains("<td>Maria</td><td>01/01/2024</td>"), qPrintable(c.text));
        QCOMPARE(c.info, QString("2 linhas"));
    }
    void csvQuotesAndSeparator()
    {
        const auto c = Preview::read(put("a.csv", "nome;nota\r\n\"Silva; Ana\";\"disse \"\"oi\"\"\"\n"), "table");
        QVERIFY2(c.text.contains("<td>Silva; Ana</td><td>disse &quot;oi&quot;</td>"), qPrintable(c.text));
        QCOMPARE(c.info, QString("2 linhas"));
    }
    void markdownNeverLoadsFromTheNet()
    {
        const auto md = Preview::markdownWithoutRemoteImages(
            "![a](https://x/y.png) ![b](foto.png) ![c][ref] <IMG src=\"http://x\"> ![d](//x/y) ![e](<http://x>) ![f](data:image/png;base64,AA) <td background='http://x'>g</td> <p style=\"background-image:url(http://x)\">h</p>\n\n[ref]: http://x/z.png");
        QVERIFY2(md.contains("![b](foto.png)"), qPrintable(md));
        QCOMPARE(md.count("!["), 1);
        QVERIFY(!md.contains("<IMG") && !md.contains("background") && md.contains(">") && md.contains("g</td>"));
    }
    void oddFiles()
    {
        QCOMPARE(Preview::read(put("bin.txt", QByteArray("a\0b", 3)), "text").text, QString("(arquivo binário)"));
        QCOMPARE(Preview::read(put("latin.txt", "a\xe7\xe3o"), "text").text, QString("ação"));
        QVERIFY(Preview::read(put("ruim.docx", "isto não é um zip"), "office").format.isEmpty());
        QVERIFY(Preview::read(m_tmp.filePath("nada.txt"), "text").format.isEmpty());
        const auto fifo = m_tmp.filePath("cano.txt");
        QCOMPARE(mkfifo(QFile::encodeName(fifo).constData(), 0600), 0);
        QVERIFY(Preview::read(fifo, "text").format.isEmpty()); // não pode travar
        QCOMPARE(Preview::read(put("grande.txt", QByteArray(700 * 1024, 'a')), "text").info, QString("começo do arquivo"));
    }
};

QTEST_MAIN(PreviewTest)
#include "preview_test.moc"
