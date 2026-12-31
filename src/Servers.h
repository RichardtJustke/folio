#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

// Servidores SSH salvos, que aparecem como discos (barra lateral e Início). Cada um guarda endereço,
// porta, chave SSH e pasta inicial; o clique monta pelo sshfs em ~/.local/share/folio/servidores/<nome>
// e ejetar desmonta. Fica em "servers" no config.json (só o caminho da chave, nunca a chave).
class Servers : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool available READ available NOTIFY changed) // sshfs instalado
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString busyLabel READ busyLabel NOTIFY changed)

public:
    explicit Servers(QObject *parent = nullptr);

    static bool available();
    bool busy() const { return !m_busyLabel.isEmpty(); }
    QString busyLabel() const { return m_busyLabel; }

    static QString mountRoot();                    // ~/.local/share/folio/servidores
    static QString mountPoint(const QString &name);
    static QVariantList list();                    // [{name, host, user, port, key, path, mounted, mountPoint}]

    Q_INVOKABLE QVariantList servers() const { return list(); }
    Q_INVOKABLE QVariantMap server(const QString &name) const;
    Q_INVOKABLE QStringList sshKeys() const;        // chaves privadas em ~/.ssh
    // salva (novo ou editado; oldName = nome anterior ao editar) e conecta
    Q_INVOKABLE bool save(const QVariantMap &server, const QString &oldName = {});
    Q_INVOKABLE void remove(const QString &name);
    Q_INVOKABLE void mount(const QString &name);    // pronto: mounted(name, path)
    Q_INVOKABLE void unmount(const QString &name);
    Q_INVOKABLE void cancel();

signals:
    void changed();
    void listChanged();
    void mounted(const QString &name, const QString &path);
    void message(const QString &text, bool error);

private:
    void setBusy(const QString &label);
    QString m_busyLabel;
    class QProcess *m_proc = nullptr;
};
