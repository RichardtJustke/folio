#include "Thumbnailer.h"

#include <QCache>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QImageReader>
#include <QMimeDatabase>
#include <QMutex>
#include <QProcess>
#include <QRunnable>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>

#include <atomic>

namespace {

constexpr int kLarge = 256;  // "large"
constexpr int kXLarge = 512; // "x-large"

QSet<QString> g_imageMimes;
QHash<QString, QString> g_thumbnailers; // mime -> Exec
QSet<QString> g_failed;
QMutex g_failedMutex;
std::atomic_bool g_quitting = false;

QThreadPool &pool()
{
    static QThreadPool p;
    return p;
}

QString cacheDir(int size)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
         + (size > kLarge ? "/thumbnails/x-large" : "/thumbnails/large");
}

QString cacheFile(const QString &uri, int size)
{
    return cacheDir(size) + "/" + QCryptographicHash::hash(uri.toUtf8(), QCryptographicHash::Md5).toHex() + ".png";
}

void parseThumbnailer(const QString &file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return;
    QString exec, tryExec;
    QStringList mimes;
    while (!f.atEnd()) {
        const auto line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.startsWith("Exec="))
            exec = line.mid(5);
        else if (line.startsWith("TryExec="))
            tryExec = line.mid(8);
        else if (line.startsWith("MimeType="))
            mimes = line.mid(9).split(';', Qt::SkipEmptyParts);
    }
    if (exec.isEmpty())
        return;
    const auto bin = tryExec.isEmpty() ? QProcess::splitCommand(exec).value(0) : tryExec;
    if (QStandardPaths::findExecutable(bin).isEmpty() && !QFileInfo(bin).isExecutable())
        return;
    for (const auto &m : mimes)
        if (!g_thumbnailers.contains(m))
            g_thumbnailers.insert(m, exec);
}

bool failed(const QString &key)
{
    QMutexLocker l(&g_failedMutex);
    return g_failed.contains(key);
}

void markFailed(const QString &key)
{
    QMutexLocker l(&g_failedMutex);
    g_failed.insert(key);
}

QImage runThumbnailer(const QString &exec, const QString &path, const QString &uri, int size)
{
    QTemporaryDir tmp;
    if (!tmp.isValid())
        return {};
    const auto out = tmp.filePath("thumb.png");
    QStringList args = QProcess::splitCommand(exec);
    for (auto &a : args) {
        a.replace("%i", path).replace("%u", uri).replace("%o", out).replace("%s", QString::number(size));
        a.replace("%%", "%");
    }
    if (args.isEmpty())
        return {};
    QProcess p;
    p.start(args.takeFirst(), args);
    bool done = false;
    for (int waited = 0; !done && waited < 10000 && !g_quitting; waited += 100)
        done = p.waitForFinished(100) || p.state() == QProcess::NotRunning;
    if (!done) {
        p.kill();
        p.waitForFinished(500);
        return {};
    }
    return QImage(out);
}

void saveToCache(QImage img, const QString &file, const QString &uri, const QFileInfo &fi, const QString &mime)
{
    const auto dir = QFileInfo(file).absolutePath();
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    img.setText("Thumb::URI", uri);
    img.setText("Thumb::MTime", QString::number(fi.lastModified().toSecsSinceEpoch()));
    img.setText("Thumb::Size", QString::number(fi.size()));
    img.setText("Thumb::Mimetype", mime);
    img.setText("Software", "folio");
    const auto tmp = file + QStringLiteral(".folio-%1.tmp").arg(quintptr(QThread::currentThreadId()));
    if (img.save(tmp, "PNG")) {
        QFile::setPermissions(tmp, QFile::ReadOwner | QFile::WriteOwner);
        QFile::remove(file);
        QFile::rename(tmp, file);
    }
}

// Miniaturas já mostradas (até 64 MB): voltar a elas não relê nem decodifica o PNG do disco
QMutex g_memoryMutex;
QCache<QString, QImage> g_memory(64 * 1024);

class ThumbResponse : public QQuickImageResponse, public QRunnable
{
public:
    ThumbResponse(const QString &id, const QSize &size)
        : m_key(id + QStringLiteral("@%1").arg(size.width())), m_path(Thumbnailer::decodeId(id.section('/', 0, 0))), m_size(size)
    {
        setAutoDelete(false);
    }

    bool fromMemory()
    {
        QMutexLocker l(&g_memoryMutex);
        if (const auto *img = g_memory.object(m_key))
            m_image = *img;
        return !m_image.isNull();
    }

    void cancel() override { m_canceled = true; } // rolou para fora da tela antes da vez dela

    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    QString errorString() const override { return m_image.isNull() ? QStringLiteral("sem miniatura") : QString(); }

    void run() override
    {
        if (!g_quitting && !m_canceled)
            m_image = Thumbnailer::load(m_path, m_size.width());
        if (!m_image.isNull() && m_size.isValid() && (m_image.width() > m_size.width() || m_image.height() > m_size.height()))
            m_image = m_image.scaled(m_size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        if (!m_image.isNull()) {
            QMutexLocker l(&g_memoryMutex);
            g_memory.insert(m_key, new QImage(m_image), qMax(1, int(m_image.sizeInBytes() / 1024)));
        }
        emit finished();
    }

private:
    QString m_key;
    std::atomic_bool m_canceled = false;
    QString m_path;
    QSize m_size;
    QImage m_image;
};

}

namespace Thumbnailer {

void init()
{
    for (const auto &m : QImageReader::supportedMimeTypes())
        g_imageMimes.insert(QString::fromLatin1(m));
    QStringList dirs = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, "thumbnailers", QStandardPaths::LocateDirectory);
    for (const auto &d : dirs) {
        QDirIterator it(d, {"*.thumbnailer"}, QDir::Files);
        while (it.hasNext())
            parseThumbnailer(it.next());
    }
}

bool isReadableImage(const QString &mime)
{
    return g_imageMimes.contains(mime);
}

bool canThumbnail(const QString &mime)
{
    return g_imageMimes.contains(mime) || g_thumbnailers.contains(mime);
}

QImage load(const QString &path, int wanted)
{
    const int size = wanted > kLarge ? kXLarge : kLarge;
    const QFileInfo fi(path);
    const auto uri = QString::fromUtf8(QUrl::fromLocalFile(fi.absoluteFilePath()).toEncoded());
    const auto file = cacheFile(uri, size);
    const auto mtime = QString::number(fi.lastModified().toSecsSinceEpoch());
    const auto key = uri + "@" + mtime;
    if (failed(key))
        return {};

    QImage cached(file);
    if (!cached.isNull() && cached.text("Thumb::MTime") == mtime)
        return cached;

    static const QMimeDatabase db;
    const auto mime = db.mimeTypeForFile(fi).name();
    QImage img;
    if (g_imageMimes.contains(mime)) {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const auto sz = reader.size();
        if (sz.isValid() && (sz.width() > size || sz.height() > size))
            reader.setScaledSize(sz.scaled(size, size, Qt::KeepAspectRatio));
        img = reader.read();
        // imagens pequenas não precisam de cache
        if (!img.isNull() && sz.isValid() && sz.width() <= size && sz.height() <= size)
            return img;
    } else if (g_thumbnailers.contains(mime)) {
        img = runThumbnailer(g_thumbnailers.value(mime), fi.absoluteFilePath(), uri, size);
        if (img.width() > size || img.height() > size)
            img = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }

    if (img.isNull()) {
        markFailed(key);
        return {};
    }
    if (!fi.absoluteFilePath().startsWith(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)))
        saveToCache(img, file, uri, fi, mime);
    return img;
}

// O Qt desmonta os gravadores de imagem ao sair: uma miniatura sendo salva nessa hora derruba o processo.
void shutdown()
{
    g_quitting = true;
    pool().waitForDone();
}

QString encodeId(const QString &path)
{
    return QString::fromLatin1(path.toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QString decodeId(const QString &id)
{
    return QString::fromUtf8(QByteArray::fromBase64(id.toLatin1(), QByteArray::Base64UrlEncoding));
}

}

ThumbnailProvider::ThumbnailProvider()
{
    pool().setMaxThreadCount(qMax(2, QThread::idealThreadCount() / 2));
}

QQuickImageResponse *ThumbnailProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    auto *resp = new ThumbResponse(id, requestedSize);
    if (resp->fromMemory()) // o sinal precisa sair depois que o Qt já se ligou a ele
        QMetaObject::invokeMethod(resp, &QQuickImageResponse::finished, Qt::QueuedConnection);
    else
        pool().start(resp);
    return resp;
}
