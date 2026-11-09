#pragma once

#include <QDBusMessage>
#include <QObject>
#include <QQmlEngine>

// Pendrives e cartões: quando um volume removível aparece no UDisks2, monta (como o GNOME e o
// udiskie fazem, sem senha para o usuário da sessão) e avisa a janela para abri-lo.
class VolumeWatcher : public QObject
{
    Q_OBJECT
    QML_ELEMENT

public:
    explicit VolumeWatcher(QObject *parent = nullptr);

signals:
    void mounted(const QString &path, const QString &name);
    void errorOccurred(const QString &message);

private slots:
    void onInterfacesAdded(const QDBusMessage &msg);

private:
    void tryMount(const QString &objectPath);
};
