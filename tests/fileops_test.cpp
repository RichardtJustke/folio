// Transferências do FileOps em pastas temporárias (a Lixeira do teste também é temporária).
#include <QtTest>

#include <sys/stat.h>
#include <unistd.h>

#include "FileOps.h"
#include "Tags.h"

class FileOpsTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_tmp;
    std::unique_ptr<FileOps> m_ops;

    QString at(const QString &rel) const { return m_tmp->filePath(rel); }
    void put(const QString &rel, const QByteArray &data)
    {
        QDir().mkpath(QFileInfo(at(rel)).absolutePath());
        QFile f(at(rel));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }
    QByteArray get(const QString &rel) const
    {
        QFile f(at(rel));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<não abriu>");
    }
    QStringList names(const QString &rel) const
    {
        return QDir(at(rel)).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
    }
    void wait() { QTRY_VERIFY_WITH_TIMEOUT(!m_ops->busy(), 20000); }

private slots:
    void initTestCase()
    {
        // no mesmo disco das pastas do teste, senão o "mover para a Lixeira" muda de caminho
        static QTemporaryDir data;
        qputenv("XDG_DATA_HOME", data.path().toUtf8());
        qputenv("XDG_CONFIG_HOME", data.path().toUtf8());
    }
    void init()
    {
        m_tmp = std::make_unique<QTemporaryDir>();
        QVERIFY(m_tmp->isValid());
        m_ops = std::make_unique<FileOps>();
        QDir().mkpath(at("dest"));
    }
    void cleanup() { m_ops.reset(); m_tmp.reset(); }

    void copyKeepsContentDatesPermissionsAndTags()
    {
        QByteArray big(20 * 1024 * 1024 + 123, 0);
        for (qsizetype i = 0; i < big.size(); ++i)
            big[i] = char(i * 31 + (i >> 12));
        put("src/big.bin", big);
        put("src/vazio", "");
        put("src/sub/a.sh", "#!/bin/sh\n");
        QFile::setPermissions(at("src/sub/a.sh"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QVERIFY(QFile::link("nao-existe", at("src/quebrado")));
        const bool tags = Tags::write(at("src/big.bin"), {"Azul"});
        const QDateTime old(QDate(2001, 2, 3), QTime(4, 5, 6));
        {
            QFile f(at("src/big.bin"));
            QVERIFY(f.open(QIODevice::Append));
            QVERIFY(f.setFileTime(old, QFileDevice::FileModificationTime));
        }
        m_ops->transfer({at("src")}, at("dest"), false);
        wait();
        QCOMPARE(get("dest/src/big.bin"), big);
        QCOMPARE(QFileInfo(at("dest/src/big.bin")).lastModified(), old);
        QCOMPARE(QFileInfo(at("dest/src/vazio")).size(), 0);
        QVERIFY(QFileInfo(at("dest/src/sub/a.sh")).isExecutable());
        QVERIFY(QFileInfo(at("dest/src/quebrado")).isSymLink());
        if (tags)
            QCOMPARE(Tags::read(at("dest/src/big.bin")), QStringList{"Azul"});
        QCOMPARE(names("dest/src"), names("src")); // nenhum temporário sobrando
        QCOMPARE(get("src/big.bin"), big);
    }

    void copyAcrossDisks()
    {
        QTemporaryDir other("/dev/shm/folio-XXXXXX");
        if (!other.isValid())
            QSKIP("sem /dev/shm");
        struct stat a, b;
        stat(other.path().toUtf8().constData(), &a);
        stat(m_tmp->path().toUtf8().constData(), &b);
        if (a.st_dev == b.st_dev)
            QSKIP("mesmo disco");
        const QByteArray data(3 * 1024 * 1024 + 7, 'x');
        put("src/f.bin", data);
        put("src/sub/g", "g");
        m_ops->transfer({at("src")}, other.path(), true);
        wait();
        QFile f(other.filePath("src/f.bin"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), data);
        QVERIFY(QFile::exists(other.filePath("src/sub/g")));
        QVERIFY(!QFile::exists(at("src")));
    }

    void virtualFileHasContent()
    {
        m_ops->transfer({"/proc/self/status"}, at("dest"), false);
        wait();
        QVERIFY(get("dest/status").contains("Pid:"));
    }

    void fifoIsRefusedInsteadOfHanging()
    {
        QCOMPARE(mkfifo(at("cano").toUtf8().constData(), 0600), 0);
        QSignalSpy err(m_ops.get(), &FileOps::errorOccurred);
        m_ops->transfer({at("cano")}, at("dest"), false);
        wait();
        QCOMPARE(err.count(), 1);
        QVERIFY(names("dest").isEmpty());
    }

    void unreadableFileReportsError()
    {
        if (geteuid() == 0)
            QSKIP("root lê tudo");
        put("segredo", "x");
        QFile::setPermissions(at("segredo"), {});
        QSignalSpy err(m_ops.get(), &FileOps::errorOccurred);
        m_ops->transfer({at("segredo")}, at("dest"), false);
        wait();
        QCOMPARE(err.count(), 1);
        QVERIFY(names("dest").isEmpty());
    }

    void duplicateInSameFolderAndUndo()
    {
        put("a.txt", "1");
        m_ops->transfer({at("a.txt")}, m_tmp->path(), false);
        wait();
        QCOMPARE(get("a (cópia).txt"), QByteArray("1"));
        m_ops->undo();
        wait();
        QVERIFY(!QFile::exists(at("a (cópia).txt")));
        QCOMPARE(get("a.txt"), QByteArray("1"));
    }

    void undoAndRedoEveryKind()
    {
        put("a.txt", "a");
        // mover
        m_ops->transfer({at("a.txt")}, at("dest"), true);
        wait();
        m_ops->undo();
        wait();
        QCOMPARE(get("a.txt"), QByteArray("a"));
        QVERIFY(m_ops->canRedo());
        m_ops->redo();
        wait();
        QCOMPARE(get("dest/a.txt"), QByteArray("a"));
        QVERIFY(!QFileInfo::exists(at("a.txt")));
        m_ops->undo(); // o refeito também se desfaz
        wait();
        // copiar
        m_ops->transfer({at("a.txt")}, at("dest"), false);
        wait();
        m_ops->undo();
        wait();
        QVERIFY(names("dest").isEmpty());
        m_ops->redo();
        wait();
        QCOMPARE(get("dest/a.txt"), QByteArray("a"));
        // Lixeira
        m_ops->trash({at("a.txt")});
        wait();
        m_ops->undo();
        wait();
        QCOMPARE(get("a.txt"), QByteArray("a"));
        m_ops->redo();
        wait();
        QVERIFY(!QFileInfo::exists(at("a.txt")));
        m_ops->undo();
        wait();
        QCOMPARE(get("a.txt"), QByteArray("a"));
        // renomear
        QCOMPARE(m_ops->rename(at("a.txt"), "b.txt"), at("b.txt"));
        QVERIFY(!m_ops->canRedo()); // ação nova descarta o refazer
        m_ops->undo();
        QCOMPARE(get("a.txt"), QByteArray("a"));
        m_ops->redo();
        QCOMPARE(get("b.txt"), QByteArray("a"));
        // pasta vazia e pasta que ganhou conteúdo
        const auto dir = m_ops->createFolder(at("dest"));
        m_ops->undo();
        wait();
        QVERIFY(!QFileInfo::exists(dir));
        m_ops->redo();
        wait();
        QVERIFY(QFileInfo(dir).isDir());
        put("dest/Nova pasta/c.txt", "c");
        m_ops->undo();
        wait();
        QVERIFY(!QFileInfo::exists(dir));
        m_ops->redo();
        wait();
        QCOMPARE(get("dest/Nova pasta/c.txt"), QByteArray("c"));
    }

    void secondJobWaitsInLine()
    {
        for (int i = 0; i < 400; ++i)
            put(QStringLiteral("muitos/%1").arg(i), "x");
        put("a.txt", "a");
        put("b.txt", "b");
        QDir().mkpath(at("dest2"));
        m_ops->transfer({at("muitos")}, at("dest"), false);
        m_ops->transfer({at("a.txt")}, at("dest2"), false);
        m_ops->transfer({at("b.txt")}, at("dest2"), true);
        m_ops->trash({at("a.txt")}); // só depois de copiado
        QCOMPARE(m_ops->queue().size(), 3);
        QCOMPARE(m_ops->queue().first().toMap().value("detail").toString(), QStringLiteral("a.txt → dest2"));
        m_ops->removeQueued(1);
        QTRY_VERIFY_WITH_TIMEOUT(!m_ops->busy() && m_ops->queue().isEmpty(), 20000);
        QTRY_VERIFY(!QFileInfo::exists(at("a.txt")));
        QCOMPARE(names("dest/muitos").size(), 400);
        QCOMPARE(names("dest2"), QStringList{"a.txt"});
        QCOMPARE(get("b.txt"), QByteArray("b"));
    }

    void pauseHoldsAndResumes()
    {
        for (int i = 0; i < 1500; ++i)
            put(QStringLiteral("muitos/%1").arg(i), "x");
        m_ops->transfer({at("muitos")}, at("dest"), false);
        m_ops->togglePause();
        QVERIFY(m_ops->paused());
        QTest::qWait(150); // termina o arquivo que já estava no meio
        const auto before = names("dest/muitos").size();
        QTest::qWait(250);
        QVERIFY(m_ops->busy());
        QCOMPARE(names("dest/muitos").size(), before);
        QVERIFY(before < 1500);
        m_ops->togglePause();
        wait();
        QCOMPARE(names("dest/muitos").size(), 1500);
        // cancelar em pausa não fica preso
        m_ops->transfer({at("muitos")}, at("."), false);
        m_ops->togglePause();
        m_ops->cancel();
        wait();
    }

    void redoNeverOverwrites()
    {
        put("a.txt", "a");
        m_ops->transfer({at("a.txt")}, at("dest"), true);
        wait();
        m_ops->undo();
        wait();
        put("dest/a.txt", "outro");
        m_ops->redo();
        wait();
        QCOMPARE(get("dest/a.txt"), QByteArray("outro"));
        QCOMPARE(get("a.txt"), QByteArray("a"));
    }

    void manySmallFiles()
    {
        for (int i = 0; i < 1000; ++i)
            put(QString("src/%1").arg(i), QByteArray(500, char('a' + i % 26)));
        QElapsedTimer t;
        t.start();
        m_ops->transfer({at("src")}, at("dest"), false);
        wait();
        qInfo() << "1000 arquivos pequenos:" << t.elapsed() << "ms";
        QCOMPARE(names("dest/src").size(), 1000);
        QCOMPARE(get("dest/src/27"), QByteArray(500, 'b'));
    }
};

QTEST_MAIN(FileOpsTest)
#include "fileops_test.moc"
