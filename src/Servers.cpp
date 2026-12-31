#include "Servers.h"

#include "CloudDrives.h"
#include "Config.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

namespace {
QString fusermount()
{
    return QStandardPaths::findExecutable("fusermount3").isEmpty() ? QStringLiteral("fusermount") : QStringLiteral("fusermount3");
}

// mensagem do ssh/sshfs em português, quando dá para reconhecer
QString friendlyError(const QString &raw)
{
    const auto e = raw.trimmed();
    if (e.contains("Permission denied"))
        return QStringLiteral("Acesso negado: confira o usuário e a chave SSH (chave com senha precisa estar no ssh-agent)");
    if (e.contains("Could not resolve hostname"))
        return QStringLiteral("Servidor não encontrado (endereço errado ou sem internet)");
    if (e.contains("Connection refused") || e.contains("Connection reset by peer"))
        return QStringLiteral("Conexão recusada: o SSH está ativo nessa porta?");
    if (e.contains("timed out", Qt::CaseInsensitive) || e.contains("No route to host"))
        return QStringLiteral("O servidor não respondeu");
    if (e.contains("Host key verification failed") || e.contains("REMOTE HOST IDENTIFICATION HAS CHANGED"))
        return QStringLiteral("A identidade do servidor mudou (known_hosts): confira antes de continuar");
    if (e.contains("No such file or directory"))
        return QStringLiteral("A pasta inicial não existe no servidor");
    const auto lines = e.split('\n', Qt::SkipEmptyParts);
    return lines.isEmpty() ? QStringLiteral("Falha ao conectar") : lines.last().left(300);
}

QJsonArray loadArray()
{
    return Config::load().value("servers").toArray();
}

void saveArray(const QJsonArray &arr)
{
    auto cfg = Config::load();
    cfg.insert("servers", arr);
    Config::save(cfg);
}
}

Servers::Servers(QObject *parent) : QObject(parent) {}

bool Servers::available()
{
    return !QStandardPaths::findExecutable("sshfs").isEmpty();
}

QString Servers::mountRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/folio/servidores";
}

QString Servers::mountPoint(const QString &name)
{
    return mountRoot() + "/" + name;
}

QVariantList Servers::list()
{
    QVariantList out;
    for (const auto &v : loadArray()) {
        auto m = v.toObject().toVariantMap();
        const auto mp = mountPoint(m.value("name").toString());
        m.insert("mountPoint", mp);
        m.insert("mounted", CloudDrives::isMounted(mp));
        out.append(m);
    }
    return out;
}

QVariantMap Servers::server(const QString &name) const
{
    for (const auto &v : list())
        if (v.toMap().value("name").toString() == name)
            return v.toMap();
    return {};
}

QStringList Servers::sshKeys() const
{
    QStringList out;
    const QDir ssh(QDir::homePath() + "/.ssh");
    for (const auto &fi : ssh.entryInfoList(QDir::Files)) {
        const auto n = fi.fileName();
        if (n.endsWith(".pub") || n.startsWith("known_hosts") || n.startsWith("authorized_keys") || n == "config"
            || n.startsWith("environment") || fi.size() > 64 * 1024)
            continue;
        QFile f(fi.absoluteFilePath());
        if (f.open(QIODevice::ReadOnly) && f.read(64).contains("PRIVATE KEY"))
            out << Config::contract(fi.absoluteFilePath());
    }
    return out;
}

bool Servers::save(const QVariantMap &in, const QString &oldName)
{
    const auto name = in.value("name").toString().trimmed();
    static const QRegularExpression valid("^[A-Za-z0-9_À-ÿ][A-Za-z0-9_À-ÿ. -]*$");
    if (!valid.match(name).hasMatch()) {
        emit message(tr("Dê um nome ao servidor (letras, números, espaço, ponto, - e _)"), true);
        return false;
    }
    // "usuario@host:porta" num campo só também vale
    QString host = in.value("host").toString().trimmed();
    QString user = in.value("user").toString().trimmed();
    int port = in.value("port").toInt();
    if (host.startsWith("ssh://") || host.startsWith("sftp://"))
        host = host.section("://", 1);
    if (const int at = host.indexOf('@'); at >= 0) {
        user = host.left(at);
        host = host.mid(at + 1);
    }
    if (const int colon = host.lastIndexOf(':'); colon > 0 && !host.contains(']')) {
        port = host.mid(colon + 1).toInt();
        host = host.left(colon);
    }
    if (host.isEmpty() || host.contains(' ')) {
        emit message(tr("Informe o endereço do servidor"), true);
        return false;
    }
    const auto key = in.value("key").toString().trimmed();
    if (!key.isEmpty() && !QFileInfo::exists(Config::expand(key))) {
        emit message(tr("Chave SSH não encontrada: %1").arg(key), true);
        return false;
    }
    QJsonObject obj{{"name", name}, {"host", host}, {"user", user}, {"port", port > 0 && port != 22 ? port : 22},
                    {"key", key}, {"path", in.value("path").toString().trimmed()}};

    auto arr = loadArray();
    int replace = -1;
    for (int i = 0; i < arr.size(); ++i) {
        const auto n = arr.at(i).toObject().value("name").toString();
        if (n == (oldName.isEmpty() ? name : oldName))
            replace = i;
        else if (n == name) {
            emit message(tr("Já existe um servidor chamado “%1”").arg(name), true);
            return false;
        }
    }
    if (replace >= 0) {
        if (CloudDrives::isMounted(mountPoint(oldName.isEmpty() ? name : oldName)))
            unmount(oldName.isEmpty() ? name : oldName); // os dados mudaram: a próxima conexão usa os novos
        arr.replace(replace, obj);
    } else {
        arr.append(obj);
    }
    saveArray(arr);
    emit listChanged();
    return true;
}

void Servers::remove(const QString &name)
{
    if (CloudDrives::isMounted(mountPoint(name)))
        unmount(name);
    auto arr = loadArray();
    for (int i = arr.size() - 1; i >= 0; --i)
        if (arr.at(i).toObject().value("name").toString() == name)
            arr.removeAt(i);
    saveArray(arr);
    QDir().rmdir(mountPoint(name)); // só se estiver vazia (desmontada)
    emit listChanged();
}

void Servers::setBusy(const QString &label)
{
    m_busyLabel = label;
    emit changed();
}

void Servers::cancel()
{
    if (m_proc)
        m_proc->kill();
}

void Servers::mount(const QString &name)
{
    const auto s = server(name);
    if (s.isEmpty())
        return;
    const auto mp = mountPoint(name);
    if (CloudDrives::isMounted(mp)) {
        emit mounted(name, mp);
        return;
    }
    if (!available()) {
        emit message(tr("Instale o sshfs para abrir servidores (pacote sshfs)"), true);
        return;
    }
    if (m_proc)
        return;
    QDir().mkpath(mp);

    const auto user = s.value("user").toString();
    const auto remote = (user.isEmpty() ? QString() : user + "@") + s.value("host").toString() + ":" + s.value("path").toString();
    QStringList opts{"reconnect", "ServerAliveInterval=15", "ServerAliveCountMax=3",
                     // sem terminal para perguntar nada: falha com mensagem em vez de travar
                     "BatchMode=yes", "StrictHostKeyChecking=accept-new", "ConnectTimeout=15",
                     "idmap=user", "follow_symlinks", "fsname=" + name, "subtype=folio"};
    if (const int port = s.value("port").toInt(); port > 0 && port != 22)
        opts << QStringLiteral("port=%1").arg(port);
    if (const auto key = s.value("key").toString(); !key.isEmpty())
        opts << "IdentityFile=" + Config::expand(key) << "IdentitiesOnly=yes";

    setBusy(tr("Conectando a “%1”").arg(name));
    m_proc = new QProcess(this);
    connect(m_proc, &QProcess::finished, this, [this, name, mp](int code, QProcess::ExitStatus st) {
        const auto err = QString::fromLocal8Bit(m_proc->readAllStandardError());
        m_proc->deleteLater();
        m_proc = nullptr;
        setBusy({});
        // o sshfs vai para o segundo plano quando a montagem está pronta
        if (st == QProcess::NormalExit && code == 0 && CloudDrives::isMounted(mp)) {
            emit mounted(name, mp);
            emit listChanged();
        } else {
            QDir().rmdir(mp);
            emit message(tr("“%1”: %2").arg(name, st == QProcess::CrashExit ? tr("conexão cancelada") : friendlyError(err)), true);
        }
    });
    m_proc->start("sshfs", {remote, mp, "-o", opts.join(',')});
    m_proc->closeWriteChannel();
    QTimer::singleShot(45000, m_proc, [this] { if (m_proc) m_proc->kill(); });
}

void Servers::unmount(const QString &name)
{
    const auto mp = mountPoint(name);
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, name, mp](int code) {
        if (code != 0) {
            const auto err = QString::fromLocal8Bit(p->readAllStandardError()).trimmed();
            emit message(err.contains("busy") ? tr("“%1” está em uso (feche os arquivos abertos dele)").arg(name)
                                              : tr("Não foi possível desconectar “%1”").arg(name), true);
        } else {
            QDir().rmdir(mp);
            emit message(tr("“%1” desconectado").arg(name), false);
        }
        p->deleteLater();
        emit listChanged();
    });
    p->start(fusermount(), {"-u", mp});
}
