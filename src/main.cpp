#include <QGuiApplication>
#include <QIcon>
#include <QJsonObject>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QElapsedTimer>
#include <QQuickItem>
#include <QQuickWindow>

#include "Config.h"
#include "FileChooserPortal.h"
#include "FileManager1.h"
#include "FileOps.h"
#include "IconProvider.h"
#include "Thumbnailer.h"
#include <QDir>
#include <QKeyEvent>
#include <QKeySequence>
#include <QTimer>
#include <QWheelEvent>

namespace {
// Tema de ícones: config.json > tema da plataforma (qt6ct) > gsettings > Adwaita
// Testes sem tocar na sessão do usuário: QT_QPA_PLATFORM=offscreen FOLIO_SNAPSHOT=/tmp/x.png
// FOLIO_KEYS="F3,Right,Ctrl+L,/,u,s" — envia as teclas à janela, salva a captura e sai.
// "swipe-right"/"swipe-left" simulam dois dedos deslizando no touchpad; "click:x:y", "rclick:x:y" e
// "hover:x:y", o mouse; "wait" só espera (cada passo leva 250 ms).
void sendSwipe(QQuickWindow *win, bool right)
{
    const QPointF pos(win->width() / 2.0, win->height() / 2.0);
    const auto send = [&](Qt::ScrollPhase phase, qreal dx) {
        QWheelEvent e(pos, win->mapToGlobal(pos), QPoint(qRound(dx), 0), QPoint(qRound(dx * 4), 0),
                      Qt::NoButton, Qt::NoModifier, phase, false);
        QGuiApplication::sendEvent(win, &e);
    };
    send(Qt::ScrollBegin, 0);
    for (int i = 0; i < 10; ++i)
        send(Qt::ScrollUpdate, right ? -20 : 20); // pixelDelta segue o conteúdo, ao contrário dos dedos
    send(Qt::ScrollEnd, 0);
}

void sendMouse(QQuickWindow *win, const QString &what)
{
    const QPointF pos(what.section(':', 1, 1).toDouble(), what.section(':', 2, 2).toDouble());
    const auto button = what.startsWith("rclick") ? Qt::RightButton : Qt::LeftButton;
    const auto send = [&](QEvent::Type type, Qt::MouseButton b, Qt::MouseButtons held) {
        QMouseEvent e(type, pos, win->mapToGlobal(pos), b, held, Qt::NoModifier);
        QGuiApplication::sendEvent(win, &e);
    };
    send(QEvent::MouseMove, Qt::NoButton, Qt::NoButton);
    if (what.startsWith("hover"))
        return;
    send(QEvent::MouseButtonPress, button, button);
    send(QEvent::MouseButtonRelease, button, Qt::NoButton);
}

void runSnapshot(QQmlApplicationEngine &engine)
{
    const auto out = qEnvironmentVariable("FOLIO_SNAPSHOT");
    if (out.isEmpty() || engine.rootObjects().isEmpty())
        return;
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (!win)
        return;
    const auto keys = qEnvironmentVariable("FOLIO_KEYS").split(',', Qt::SkipEmptyParts);
    for (int i = 0; i < keys.size(); ++i) {
        QTimer::singleShot(1500 + i * 250, win, [win, key = keys.at(i)] {
            if (key.startsWith("swipe-"))
                return sendSwipe(win, key == "swipe-right");
            if (key.contains(':'))
                return sendMouse(win, key);
            if (key == "wait")
                return;
            const auto combo = QKeySequence(QString(key).replace("comma", ","))[0];
            const auto text = combo.keyboardModifiers() & ~Qt::ShiftModifier ? QString()
                            : key.size() == 1 ? key : key.compare("space", Qt::CaseInsensitive) == 0 ? QStringLiteral(" ") : QString();
            QKeyEvent press(QEvent::KeyPress, combo.key(), combo.keyboardModifiers(), text);
            QKeyEvent release(QEvent::KeyRelease, combo.key(), combo.keyboardModifiers(), text);
            QGuiApplication::sendEvent(win, &press);
            QGuiApplication::sendEvent(win, &release);
        });
    }
    QTimer::singleShot(2200 + keys.size() * 250, win, [win, out] {
        win->grabWindow().save(out);
        QCoreApplication::quit();
    });
}

// Desenvolvimento: FOLIO_BENCH="/pastaA:/pastaB" mede a interface e sai. Alterna entre as duas pastas
// (tempo até o primeiro quadro com os arquivos) e depois rola a primeira até o fim (tempo de cada quadro).
QQuickItem *findItem(QQuickItem *root, const QString &name)
{
    if (root->objectName() == name)
        return root;
    for (auto *c : root->childItems())
        if (auto *hit = findItem(c, name))
            return hit;
    return nullptr;
}

void startBench(QQuickWindow *win, const QStringList &dirs);

void runBench(QQmlApplicationEngine &engine)
{
    const auto dirs = qEnvironmentVariable("FOLIO_BENCH").split(':', Qt::SkipEmptyParts);
    if (dirs.size() < 2 || engine.rootObjects().isEmpty())
        return;
    if (auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first()))
        QTimer::singleShot(1500, win, [win, dirs] { startBench(win, dirs); });
}

void startBench(QQuickWindow *win, const QStringList &dirs)
{
    auto *list = findItem(win->contentItem(), "fileList");
    auto *model = list ? qvariant_cast<QObject *>(list->property("fileModel")) : nullptr;
    if (!model) {
        fprintf(stderr, "FOLIO_BENCH: lista não encontrada\n");
        return QCoreApplication::exit(1);
    }
    struct State {
        QElapsedTimer clock;
        QList<double> nav, scroll;
        int step = 0;
        bool scrolling = false;
    };
    const auto st = std::make_shared<State>();
    const auto report = [](const char *what, QList<double> v) {
        std::sort(v.begin(), v.end());
        if (!v.isEmpty())
            fprintf(stderr, "%s: n=%d mediana=%.1f p95=%.1f max=%.1f ms\n", what, int(v.size()),
                    v.at(v.size() / 2), v.at(v.size() * 95 / 100), v.last());
    };
    constexpr int kNavs = 20;
    const auto next = [=] {
        st->clock.start();
        model->setProperty("path", dirs.at(st->step % 2 ? 0 : 1));
    };
    // o quadro é contado depois de desenhado; a listagem chega em outra volta do laço
    QObject::connect(win, &QQuickWindow::frameSwapped, win, [=] {
        if (st->scrolling) {
            st->scroll.append(st->clock.nsecsElapsed() / 1e6);
            const qreal y = list->property("contentY").toReal() + 90;
            const qreal end = list->property("contentHeight").toReal() - list->height();
            if (y > end || st->scroll.size() >= 400) {
                report("troca de pasta", st->nav);
                report("quadro ao rolar", st->scroll);
                return QCoreApplication::exit(0);
            }
            st->clock.start();
            list->setProperty("contentY", y);
            win->update();
        }
    });
    QObject::connect(model, SIGNAL(entriesChanged()), win, SLOT(update()));
    auto *watch = new QTimer(win);
    watch->setInterval(0);
    QObject::connect(watch, &QTimer::timeout, win, [=] {
        if (model->property("loading").toBool() || model->property("path").toString() != dirs.at(st->step % 2 ? 0 : 1))
            return;
        win->grabWindow(); // força montar e desenhar tudo o que está visível
        st->nav.append(st->clock.nsecsElapsed() / 1e6);
        watch->stop();
        if (++st->step < kNavs)
            QTimer::singleShot(350, win, [=] { next(); watch->start(); });
        else
            QTimer::singleShot(600, win, [=] { st->scrolling = true; st->clock.start(); win->update(); });
    });
    next();
    watch->start();
}

void setupIconTheme()
{
    auto theme = Config::load().value("iconTheme").toString();
    if (theme.isEmpty() && !QIcon::themeName().isEmpty() && QIcon::themeName() != "hicolor")
        return;
    if (theme.isEmpty()) {
        QProcess p;
        p.start("gsettings", {"get", "org.gnome.desktop.interface", "icon-theme"});
        if (p.waitForFinished(1000))
            theme = QString::fromUtf8(p.readAllStandardOutput()).trimmed().remove('\'');
    }
    QIcon::setThemeName(theme.isEmpty() ? "Adwaita" : theme);
    QIcon::setFallbackThemeName("hicolor");
}
}

int main(int argc, char *argv[])
{
    QQuickWindow::setDefaultAlphaBuffer(true);
    QGuiApplication app(argc, argv);
    app.setApplicationName("folio");
    app.setOrganizationName("folio");
    app.setDesktopFileName("folio"); // app_id no Wayland -> casa com a window rule
    app.setWindowIcon(QIcon(QStringLiteral(":/qt/qml/Folio/assets/folio.svg")));
    QQuickStyle::setStyle("Basic");

    setupIconTheme();
    Thumbnailer::init();
    QObject::connect(&app, &QCoreApplication::aboutToQuit, [] { Thumbnailer::shutdown(); });

    // Janela única: se já há um Folio aberto, ele abre a pasta numa aba nova e este processo sai.
    // (--new-window = Ctrl+N; --dbus-service = ativação pelo D-Bus)
    const auto args = QCoreApplication::arguments();
    // folio --set-portal on|off: liga/desliga o Folio como seletor de "Abrir"/"Salvar como" (igual às Configurações)
    if (const auto i = args.indexOf("--set-portal"); i > 0) {
        FileOps ops;
        const bool on = args.value(i + 1) != "off";
        const bool ok = ops.setPortalEnabled(on);
        qInfo("Seletor de arquivos do Folio: %s", ok ? (on ? "ligado" : "desligado") : "falhou");
        return ok ? 0 : 1;
    }
    const bool portal = args.contains("--portal");
    const auto pickAt = args.indexOf("--pick"); // teste do seletor: --pick open|save|dir
    if (Config::load().value("singleWindow").toBool() && qEnvironmentVariableIsEmpty("FOLIO_SNAPSHOT")
        && !portal && pickAt < 0 && !args.contains("--new-window") && !args.contains("--dbus-service")) {
        FileOps probe;
        if (FolioInstance::forward(probe.startPath(), probe.startReveal()))
            return 0;
    }

    QQmlApplicationEngine engine;
    // Antes do QML: o Main.qml liga os sinais assim que é criado
    auto *fileManager1 = new FileManager1(&app);
    engine.rootContext()->setContextProperty("fileManager1", fileManager1);
    engine.addImageProvider("icon", new IconProvider);
    engine.addImageProvider("thumb", new ThumbnailProvider);
    engine.addImageProvider("fileicon", new FileIconProvider);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    // seletor de arquivos do xdg-desktop-portal: sem janela principal, uma janela por pedido
    if (portal || pickAt > 0) {
        app.setQuitOnLastWindowClosed(false);
        app.setDesktopFileName("folio-picker"); // app_id próprio: o compositor pode deixar flutuando
        auto *chooser = new FileChooserPortal(&engine, &app);
        if (portal && !chooser->registerOnBus()) {
            qWarning("folio --portal: não foi possível registrar %s", FileChooserPortal::kService);
            return 1;
        }
        if (pickAt > 0) {
            chooser->showLocal(args.value(pickAt + 1, "open"));
            app.setQuitOnLastWindowClosed(true);
        }
        // teste: FOLIO_KEYS vale para a primeira janela do seletor que aparecer
        const auto keys = qEnvironmentVariable("FOLIO_KEYS").split(',', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i)
            QTimer::singleShot(1500 + i * 250, &app, [&app, key = keys.at(i)] {
                for (auto *w : app.topLevelWindows()) {
                    if (!w->isVisible())
                        continue;
                    const auto combo = QKeySequence(key)[0];
                    QKeyEvent press(QEvent::KeyPress, combo.key(), combo.keyboardModifiers(), key.size() == 1 ? key : QString());
                    QKeyEvent release(QEvent::KeyRelease, combo.key(), combo.keyboardModifiers(), key.size() == 1 ? key : QString());
                    QGuiApplication::sendEvent(w, &press);
                    QGuiApplication::sendEvent(w, &release);
                    break;
                }
            });
        if (!qEnvironmentVariableIsEmpty("FOLIO_SNAPSHOT"))
            QTimer::singleShot(2500 + keys.size() * 250, &app, [&app] {
                for (auto *w : app.topLevelWindows())
                    if (auto *qw = qobject_cast<QQuickWindow *>(w); qw && qw->isVisible()) {
                        qw->grabWindow().save(qEnvironmentVariable("FOLIO_SNAPSHOT"));
                        break;
                    }
                QCoreApplication::quit();
            });
        return app.exec();
    }

    engine.loadFromModule("Folio", "Main");
    // em teste (FOLIO_SNAPSHOT) só entra no D-Bus num barramento privado (FOLIO_TEST_BUS)
    if ((qEnvironmentVariableIsEmpty("FOLIO_SNAPSHOT") && qEnvironmentVariableIsEmpty("FOLIO_BENCH")) || !qEnvironmentVariableIsEmpty("FOLIO_TEST_BUS")) {
        fileManager1->registerOnBus();
        (new FolioInstance(fileManager1))->registerOnBus();
    }
    runSnapshot(engine);
    runBench(engine);
    return app.exec();
}
