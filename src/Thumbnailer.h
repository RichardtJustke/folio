#pragma once

#include <QImage>
#include <QQuickAsyncImageProvider>
#include <QThreadPool>
#include <QString>

// Miniaturas pela especificação freedesktop (~/.cache/thumbnails/large, e x-large para as grandes).
// Imagens são geradas internamente; outros tipos usam os .thumbnailer do sistema
// (/usr/share/thumbnailers: ffmpegthumbnailer, evince, gnome-desktop...).
namespace Thumbnailer {
void init(); // chamar no main antes de qualquer thread usar
bool canThumbnail(const QString &mime);
bool isReadableImage(const QString &mime);
QImage load(const QString &path, int size = 256); // cache ou gera (bloqueante); acima de 256, a de 512
QString encodeId(const QString &path);
QString decodeId(const QString &id);
void shutdown(); // ao sair: descarta a fila e espera as miniaturas em andamento
}

// image://thumb/<id base64url>/<mtime>
class ThumbnailProvider : public QQuickAsyncImageProvider
{
public:
    ThumbnailProvider();
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
};
