#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <QUrl>
#include <QVariantList>

// Prateleira: lista de arquivos separados de várias pastas para levar juntos a um lugar só.
// Guarda apenas os caminhos (os arquivos não saem de onde estão) e continua lá ao reabrir o Folio.
class Shelf : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QStringList paths READ paths NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed) // como no FileModel, mais "missing"
    Q_PROPERTY(int count READ count NOTIFY changed)

public:
    explicit Shelf(QObject *parent = nullptr);
    QStringList paths() const { return m_paths; }
    QVariantList entries() const { return m_entries; }
    int count() const { return int(m_paths.size()); }

    Q_INVOKABLE int add(const QStringList &paths); // quantos entraram (repetidos não contam)
    Q_INVOKABLE int addUrls(const QList<QUrl> &urls);
    Q_INVOKABLE void remove(const QString &path);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void refresh(); // tira o que foi movido ou apagado

signals:
    void changed();

private:
    void save() const;
    QStringList m_paths;
    QVariantList m_entries;
    quint64 m_generation = 0;
};
