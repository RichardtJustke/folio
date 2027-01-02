#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>

#include <atomic>
#include <memory>
#include <vector>

// Índice dos nomes de uma árvore de pastas: responde na hora o que a varredura do disco levaria segundos.
// Fica de fora: ocultos, o conteúdo de node_modules e discos de rede/nuvem montados lá dentro.
class FileIndex
{
public:
    struct Filter {
        QString kind;        // "", dir, image, video, audio, doc, code, archive
        qint64 minSize = 0;  // em bytes; 0 = qualquer
        int days = 0;        // modificado nos últimos N dias; 0 = qualquer
        bool empty() const { return kind.isEmpty() && minSize <= 0 && days <= 0; }
        bool needsStat() const { return minSize > 0 || days > 0; }
    };
    struct Hit {
        QString path;
        bool isDir = false;
        qint64 size = 0;
        QDateTime modified;
    };
    struct Result {
        QList<Hit> hits;
        int total = 0; // quantos casaram, mesmo os que não couberam na lista
    };
    using Ptr = std::shared_ptr<const FileIndex>;
    using Cancel = std::shared_ptr<std::atomic_bool>;

    static Ptr build(const QString &root);
    static Ptr load(const QString &file, const QString &root); // nulo se não existe ou não confere
    bool save(const QString &file) const;

    // boost: caminhos que sobem na lista (recentes)
    Result search(const QString &query, const Filter &filter, int limit,
                  const QStringList &boost = {}, const Cancel &cancel = {}) const;
    int size() const { return int(m_items.size()); }

    // sem acento e em minúsculas, letra a letra (mesmo comprimento do original)
    static QString fold(const QString &s);
    static QStringList terms(const QString &query);
    static bool matchesKind(const QString &name, bool isDir, const QString &kind);
    // nome em HTML com os trechos achados entre <b></b>
    static QString highlight(const QString &name, const QString &query);

private:
    struct Item {
        quint32 name;   // posição em m_text
        quint32 folded; // idem, sem acento e em minúsculas (a mesma, se não muda nada)
        quint32 parent; // índice da pasta; a raiz aponta para si
        quint32 isDir;
    };
    QByteArray pathOf(quint32 i) const;
    quint32 addText(const QByteArray &s);

    QByteArray m_root;
    QByteArray m_text; // nomes em UTF-8, cada um terminado em \0
    std::vector<Item> m_items;
};
