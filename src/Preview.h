#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QQuickTextDocument>
#include <QSize>
#include <QString>

// Conteúdo de um arquivo pronto para mostrar na prévia, lido em segundo plano.
namespace Preview {
struct Content {
    QString format; // "plain", "code", "markdown", "html"; vazio = não deu para ler
    QString text;
    QString info;   // "120 linhas", "1920 × 1080"
};
// "markdown", "code", "text", "office", "table", "pdf", "font", "image" ou ""
QString kindOf(const QString &name, const QString &mime);
Content read(const QString &path, const QString &kind);
QString markdownWithoutRemoteImages(QString md);
}

class PreviewDoc : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString path MEMBER m_path NOTIFY sourceChanged)
    Q_PROPERTY(QString kind MEMBER m_kind NOTIFY sourceChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loaded)
    Q_PROPERTY(QString format READ format NOTIFY loaded)
    Q_PROPERTY(QString text READ text NOTIFY loaded)
    Q_PROPERTY(QString info READ info NOTIFY loaded)

public:
    explicit PreviewDoc(QObject *parent = nullptr);
    bool loading() const { return m_loading; }
    QString format() const { return m_content.format; }
    QString text() const { return m_content.text; }
    QString info() const { return m_content.info; }
    Q_INVOKABLE QString kindOf(const QString &name, const QString &mime) const { return Preview::kindOf(name, mime); }

signals:
    void sourceChanged();
    void loaded();

private:
    void load();
    QString m_path, m_kind;
    Preview::Content m_content;
    bool m_loading = false;
    bool m_queued = false;
    quint64 m_generation = 0;
};

class CodeHighlighter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickTextDocument *document READ document WRITE setDocument NOTIFY changed)
    Q_PROPERTY(QString fileName MEMBER m_fileName NOTIFY changed) // decide a linguagem
    Q_PROPERTY(bool dark MEMBER m_dark NOTIFY changed)
    Q_PROPERTY(bool enabled MEMBER m_enabled NOTIFY changed)

public:
    explicit CodeHighlighter(QObject *parent = nullptr);
    QQuickTextDocument *document() const { return m_document; }
    void setDocument(QQuickTextDocument *d);

signals:
    void changed();

private:
    void apply();
    QQuickTextDocument *m_document = nullptr;
    class Rules;
    Rules *m_rules = nullptr;
    QString m_fileName;
    bool m_dark = true;
    bool m_enabled = true;
};
