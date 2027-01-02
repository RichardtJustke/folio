#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QPointer>
#include <QQmlEngine>
#include <QTimer>

#include "FileModel.h"

// Mosaico de fotos: as imagens e os vídeos da pasta em linhas que enchem a largura sem cortar nada,
// separados por mês (mais novo primeiro). As proporções vêm do cabeçalho dos arquivos, em segundo plano.
class PhotoRows : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(FileModel *source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(bool active MEMBER m_active NOTIFY layoutWanted) // fora da vista Fotos não lê nada
    Q_PROPERTY(qreal width MEMBER m_width NOTIFY layoutWanted)
    Q_PROPERTY(qreal rowHeight MEMBER m_rowHeight NOTIFY layoutWanted)
    Q_PROPERTY(int count READ count NOTIFY laidOut) // fotos e vídeos
    Q_PROPERTY(bool measuring READ measuring NOTIFY laidOut)

public:
    enum Roles { TitleRole = Qt::UserRole + 1, CellsRole, HeightRole };
    static constexpr int kGap = 4;

    explicit PhotoRows(QObject *parent = nullptr);
    FileModel *source() const { return m_source; }
    void setSource(FileModel *m);
    int count() const { return m_count; }
    bool measuring() const { return m_measuring; }

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE int rowOf(int entry) const;
    Q_INVOKABLE int ordinal(int entry) const; // 1ª, 2ª… foto na ordem da tela; 0 = não está aqui
    // foto vizinha: dx anda na ordem, dy vai para a linha acima/abaixo; -1 = não há
    Q_INVOKABLE int neighbor(int entry, int dx, int dy) const;

signals:
    void sourceChanged();
    void layoutWanted();
    void laidOut();

private:
    struct Cell { int entry; qreal x; qreal width; bool operator==(const Cell &) const = default; };
    struct Row { QString title; QList<Cell> cells; qreal height; };
    void update(); // mede o que falta e refaz as linhas
    void layout();

    QPointer<FileModel> m_source;
    QList<Row> m_rows;
    QHash<QString, qreal> m_aspect; // caminho@data → largura/altura
    QTimer m_later;
    qreal m_width = 0;
    qreal m_rowHeight = 180;
    int m_count = 0;
    quint64 m_generation = 0;
    bool m_active = false;
    bool m_measuring = false;
};
