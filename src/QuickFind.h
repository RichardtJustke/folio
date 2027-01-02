#pragma once

#include <QDateTime>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

#include <atomic>
#include <memory>

// Busca rápida (Ctrl+P): arquivos recentes (recently-used.xbel) e nomes em toda a pasta pessoal, por um
// índice (FileIndex) guardado em ~/.cache/folio e refeito a cada uso. Vazio e sem filtro = só os recentes.
// itens que chegaram há pouco nas pastas do usuário (baixados, copiados, criados), mais novos primeiro
QList<QPair<QDateTime, QString>> recentlyAdded(int limit);

class QuickFind : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged) // [{path, name, rich, location, isDir, icon, size, modified}]
    Q_PROPERTY(int total READ total NOTIFY resultsChanged) // quantos casaram, mesmo os que não couberam
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)

public:
    explicit QuickFind(QObject *parent = nullptr);
    ~QuickFind() override;

    QVariantList results() const { return m_results; }
    bool searching() const { return m_searching; }
    int total() const { return m_total; }

    // filters: { kind: "image"…, minSize: bytes, days: N }
    Q_INVOKABLE void search(const QString &query, const QVariantMap &filters = {});
    Q_INVOKABLE void prepare(); // atualiza o índice em segundo plano e refaz a busca se algo mudou
    Q_INVOKABLE void cancel();
    // recentes do recently-used.xbel, mais novos primeiro: [{path, name, location, isDir, icon, used}]
    Q_INVOKABLE static QVariantList recent(int limit = 12);
    // varre as pastas do usuário em segundo plano e responde com addedReady (mesmo formato de recent)
    Q_INVOKABLE void requestAdded(int limit = 12);

signals:
    void resultsChanged();
    void searchingChanged();
    void addedReady(const QVariantList &items);

private:
    QVariantList m_results;
    int m_total = 0;
    QString m_query;
    QVariantMap m_filters;
    bool m_open = false;
    bool m_searching = false;
    quint64 m_generation = 0;
    std::shared_ptr<std::atomic_bool> m_cancel;
};
