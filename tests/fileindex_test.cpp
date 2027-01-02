// Índice de nomes: o que entra, a ordem dos resultados, os filtros e o cache em disco.
#include <QtTest>

#include "FileIndex.h"

class FileIndexTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_tmp;
    FileIndex::Ptr m_index;

    void put(const QString &rel, qint64 size = 1, int daysAgo = 0)
    {
        const auto p = m_tmp.filePath("raiz/" + rel);
        QDir().mkpath(QFileInfo(p).absolutePath());
        QFile f(p);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QVERIFY(f.resize(size));
        QVERIFY(f.setFileTime(QDateTime::currentDateTime().addDays(-daysAgo), QFileDevice::FileModificationTime));
    }
    QStringList find(const QString &q, const FileIndex::Filter &f = {}, const QStringList &boost = {})
    {
        QStringList out;
        for (const auto &h : m_index->search(q, f, 50, boost).hits)
            out << h.path.mid(m_tmp.filePath("raiz/").size());
        return out;
    }

private slots:
    void initTestCase()
    {
        put("Relatório final.pdf", 3000, 2);
        put("relatorio.txt", 10, 40);
        put("meu relatorio antigo.odt", 20, 400);
        put("Projetos/casa/nota.md", 5);
        put("Projetos/casa/prerelatorio.md", 5, 100);
        put("Projetos/site/nota.md", 5, 100);
        put("Projetos/site/node_modules/relatorio.js");
        put(".oculto/relatorio.txt");
        put("video.mp4", 5 * 1024 * 1024, 3);
        put("a<b>&c.txt", 1, 50);
        QFile::link(m_tmp.filePath("raiz"), m_tmp.filePath("raiz/Projetos/volta")); // atalho em círculo
        m_index = FileIndex::build(m_tmp.filePath("raiz"));
    }
    void findsIgnoringAccentsAndCase()
    {
        const QStringList want{"relatorio.txt", "Relatório final.pdf", "meu relatorio antigo.odt", "Projetos/casa/prerelatorio.md"};
        QCOMPARE(find("relatorio"), want);
        QCOMPARE(find("RELATÓRIO"), want);
    }
    void skipsHiddenAndNodeModules()
    {
        for (const auto &p : find("relatorio"))
            QVERIFY(!p.contains("oculto") && !p.contains("node_modules/"));
        QCOMPARE(find("node_modules"), QStringList{"Projetos/site/node_modules"});
    }
    void wordsMayBeInFolders()
    {
        QCOMPARE(find("casa nota"), QStringList{"Projetos/casa/nota.md"});
        QCOMPARE(find("nota").size(), 2);
        QVERIFY(find("nota inexistente").isEmpty());
        QVERIFY(find("zzz").isEmpty());
    }
    void recentFilesComeFirst()
    {
        QCOMPARE(find("nota", {}, {m_tmp.filePath("raiz/Projetos/site/nota.md")}).first(), QString("Projetos/site/nota.md"));
    }
    void filters()
    {
        QCOMPARE(find("", {"video"}), QStringList{"video.mp4"});
        QCOMPARE(find("", {"", 1024}), (QStringList{"video.mp4", "Relatório final.pdf"})); // maiores primeiro
        QCOMPARE(find("relatorio", {"", 0, 7}), QStringList{"Relatório final.pdf"});
        QCOMPARE(find("casa", {"dir"}), QStringList{"Projetos/casa"});
        QVERIFY(find("relatorio", {"image"}).isEmpty());
    }
    void highlightEscapesAndMarks()
    {
        QCOMPARE(FileIndex::highlight("Relatório final.pdf", "relatorio FIN"), QString("<b>Relatório</b> <b>fin</b>al.pdf"));
        QCOMPARE(FileIndex::highlight("a<b>&c.txt", "b"), QString("a&lt;<b>b</b>&gt;&amp;c.txt"));
    }
    void deletedFilesDisappear()
    {
        put("sumiu.txt");
        const auto idx = FileIndex::build(m_tmp.filePath("raiz"));
        QCOMPARE(idx->search("sumiu", {}, 10).hits.size(), 1);
        QFile::remove(m_tmp.filePath("raiz/sumiu.txt"));
        QCOMPARE(idx->search("sumiu", {}, 10).hits.size(), 0);
    }
    void cacheRoundTripAndDamage()
    {
        const auto file = m_tmp.filePath("indice.bin"), root = m_tmp.filePath("raiz");
        QVERIFY(m_index->save(file));
        QCOMPARE(QFile::permissions(file) & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
        const auto back = FileIndex::load(file, root);
        QVERIFY(back);
        QCOMPARE(back->search("relatorio", {}, 50).hits.size(), 4);
        QVERIFY(!FileIndex::load(file, "/outra"));
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const auto good = f.readAll();
        f.close();
        for (qsizetype cut = 0; cut < good.size(); cut += 7) { // cortado em qualquer ponto
            QFile w(m_tmp.filePath("ruim.bin"));
            QVERIFY(w.open(QIODevice::WriteOnly));
            w.write(good.left(cut));
            w.close();
            QVERIFY(!FileIndex::load(w.fileName(), root));
        }
        for (qsizetype at = 0; at < good.size(); at += 3) { // byte trocado: recusa ou continua utilizável
            auto bad = good;
            bad[at] = char(0xff);
            QFile w(m_tmp.filePath("ruim.bin"));
            QVERIFY(w.open(QIODevice::WriteOnly));
            w.write(bad);
            w.close();
            if (const auto idx = FileIndex::load(w.fileName(), root))
                idx->search("relatorio", {}, 50);
        }
    }
    void speed()
    {
        // mede numa árvore de verdade: FOLIO_INDEX_ROOT=/caminho
        const auto root = qEnvironmentVariable("FOLIO_INDEX_ROOT");
        if (root.isEmpty())
            QSKIP("sem FOLIO_INDEX_ROOT");
        QElapsedTimer t;
        t.start();
        const auto idx = FileIndex::build(root);
        const auto built = t.restart();
        QVERIFY(idx->save(m_tmp.filePath("v.bin")));
        const auto saved = t.restart();
        QVERIFY(FileIndex::load(m_tmp.filePath("v.bin"), root));
        const auto loaded = t.restart();
        idx->search("a", {}, 60);
        const auto one = t.restart();
        idx->search("config main", {}, 60);
        const auto two = t.restart();
        idx->search("", {"", 100 << 20, 0}, 60);
        qInfo("%d itens: varre %lld ms, grava %lld, lê %lld, busca %lld e %lld, por tamanho %lld", idx->size(), built, saved, loaded, one, two, t.elapsed());
    }
};

QTEST_MAIN(FileIndexTest)
#include "fileindex_test.moc"
