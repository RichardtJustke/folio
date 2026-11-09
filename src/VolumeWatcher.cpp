#include "VolumeWatcher.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFileInfo>

namespace {
const QString kService = QStringLiteral("org.freedesktop.UDisks2");
const QString kBlock = QStringLiteral("org.freedesktop.UDisks2.Block");
const QString kFilesystem = QStringLiteral("org.freedesktop.UDisks2.Filesystem");
const QString kProps = QStringLiteral("org.freedesktop.DBus.Properties");
}

VolumeWatcher::VolumeWatcher(QObject *parent) : QObject(parent)
{
    QDBusConnection::systemBus().connect(kService, QStringLiteral("/org/freedesktop/UDisks2"),
                                         QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                         QStringLiteral("InterfacesAdded"), this,
                                         SLOT(onInterfacesAdded(QDBusMessage)));
}

void VolumeWatcher::onInterfacesAdded(const QDBusMessage &msg)
{
    const auto args = msg.arguments();
    if (args.size() < 2)
        return;
    const auto path = qvariant_cast<QDBusObjectPath>(args.at(0)).path();
    QMap<QString, QVariantMap> ifaces;
    qvariant_cast<QDBusArgument>(args.at(1)) >> ifaces;
    // o Filesystem pode chegar junto com o Block ou depois, quando o udev termina de ler a partição
    if (ifaces.contains(kFilesystem))
        tryMount(path);
}

void VolumeWatcher::tryMount(const QString &objectPath)
{
    auto bus = QDBusConnection::systemBus();
    auto get = QDBusMessage::createMethodCall(kService, objectPath, kProps, QStringLiteral("GetAll"));
    get << kBlock;
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(get), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, objectPath](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        QDBusPendingReply<QVariantMap> reply = *w;
        if (reply.isError())
            return;
        const auto block = reply.value();
        // HintAuto: mídia removível que o udisks considera montável automaticamente (pendrive, cartão SD)
        if (!block.value("HintAuto").toBool() || block.value("HintIgnore").toBool() || block.value("HintSystem").toBool())
            return;
        auto label = block.value("IdLabel").toString();

        auto mount = QDBusMessage::createMethodCall(kService, objectPath, kFilesystem, QStringLiteral("Mount"));
        mount << QVariantMap{};
        auto *m = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(mount, 60000), this);
        connect(m, &QDBusPendingCallWatcher::finished, this, [this, label](QDBusPendingCallWatcher *m) {
            m->deleteLater();
            QDBusPendingReply<QString> r = *m;
            if (r.isError()) {
                // outro programa (ou outra janela do Folio) já montou: não é erro para o usuário
                if (!r.error().name().endsWith(QLatin1String("AlreadyMounted")))
                    emit errorOccurred(r.error().message());
                return;
            }
            const auto path = r.value();
            emit mounted(path, label.isEmpty() ? QFileInfo(path).fileName() : label);
        });
    });
}
