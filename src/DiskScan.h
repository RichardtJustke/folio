#pragma once

#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

#include <atomic>
#include <memory>

// Limpeza de disco: mede quanto cada pasta ocupa de verdade (blocos no disco, sem seguir links nem
// entrar em outros discos) e guarda os maiores arquivos.
class DiskScan : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    Q_PROPERTY(int scanned READ scanned NOTIFY scannedChanged) // itens lidos até agora
    Q_PROPERTY(QString root READ root NOTIFY resultChanged)
    Q_PROPERTY(qint64 total READ total NOTIFY resultChanged)
    Q_PROPERTY(QVariantList biggestFiles READ biggestFiles NOTIFY resultChanged) // [{path, name, location, isDir, size, icon}]
    Q_PROPERTY(int revision READ revision NOTIFY resultChanged)

public:
    struct Result {
        QString root;
        qint64 total = 0;
        QHash<QString, qint64> dirs; // pasta -> bytes ocupados (recursivo)
        QList<QPair<qint64, QString>> files; // maiores primeiro
    };

    explicit DiskScan(QObject *parent = nullptr);
    ~DiskScan() override;

    bool scanning() const { return m_scanning; }
    int scanned() const { return m_scanned; }
    QString root() const { return m_result.root; }
    qint64 total() const { return m_result.total; }
    QVariantList biggestFiles() const { return m_files; }
    int revision() const { return m_revision; }

    Q_INVOKABLE void scan(const QString &root);
    Q_INVOKABLE void cancel();
    // conteúdo de uma pasta já medida, do maior para o menor
    Q_INVOKABLE QVariantList children(const QString &dir) const;
    // desconta da medição o que já foi apagado ([{path, size}]), sem varrer tudo de novo
    Q_INVOKABLE void forget(const QVariantList &items);

signals:
    void scanningChanged();
    void scannedChanged();
    void resultChanged();

private:
    Result m_result;
    QVariantList m_files;
    bool m_scanning = false;
    int m_scanned = 0;
    int m_revision = 0;
    quint64 m_generation = 0;
    std::shared_ptr<std::atomic_bool> m_cancel;
};
