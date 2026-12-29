// fingerless: operates any app on this computer from a typed or spoken command,
// and pairs with Thumbless on the user's phone.

#include <QGuiApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QKeySequence>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVector>

#include "backend.h"
#include "dock.h"
#include "theme.h"
#include "translator.h"

namespace {

QString socketPath() { return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/fingerless.sock"; }

// Hands the words to the copy that is already running. False if there is none.
bool tellRunning(const QString &message) {
    QLocalSocket socket;
    socket.connectToServer(socketPath());
    if (!socket.waitForConnected(500))
        return false;
    socket.write(message.toUtf8());
    socket.waitForBytesWritten(1000);
    socket.disconnectFromServer();
    return true;
}

// What the command line asks for, in the words that a running copy takes.
QString wanted(const QCoreApplication &app) {
    QCommandLineParser parser;
    parser.setApplicationDescription("Operates any app on this computer from a typed or spoken command.");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({"background", "Start without showing the window."});
    parser.addPositionalArgument("action", "listen: start listening, or stop and run what was said. run: carry out the words that follow.", "[listen | run <command>]");
    parser.process(app);
    const QStringList words = parser.positionalArguments();
    if (words.isEmpty())
        return parser.isSet("background") ? "background" : "show";
    if (words.first() == "listen" && words.size() == 1)
        return "listen";
    if (words.first() == "run" && words.size() > 1)
        return "run " + words.mid(1).join(' ');
    parser.showHelp(1);
}

} // namespace

int main(int argc, char *argv[]) {
    QCoreApplication::setApplicationName("fingerless");
    QCoreApplication::setApplicationVersion("0.2.0");
    const bool looking = qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT");
    QString message;
    {
        // Settled before there is a connection to the display, which takes longer than all of this. Whoever pressed a key to
        // open the window is waiting, and --help has to work without a display.
        int count = argc;
        QVector<char *> copy(argv, argv + argc + 1);
        QCoreApplication early(count, copy.data());
        message = wanted(early);
        if (!looking && tellRunning(message))
            return 0;
    }
    QGuiApplication app(argc, argv);

    // Matches the window to fingerless.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName("fingerless");
    app.setWindowIcon(QIcon::fromTheme("fingerless", QIcon(":/fingerless.svg")));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    // A picture for the README never shows the user's own settings.
    Backend backend(nullptr, nullptr, looking ? qEnvironmentVariable("FINGERLESS_SETTINGS", "/nonexistent/settings.json") : QString());

    Dock dock;

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("dock", &dock);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    // The phone may need this computer long after the window was closed, so
    // the window decides when that ends the app.
    app.setQuitOnLastWindowClosed(false);
    auto *main = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    const auto bringUp = [main, &dock] {
        if (main->isActive())
            return;
        dock.prepare([main] {
            if (main->isActive())
                return;
            // A window can't move itself between workspaces or take the keyboard,
            // but a new one gets both. Not show(), which makes a visible window fill the screen.
            main->setVisible(false);
            main->setVisible(true);
        });
    };
    backend.setInFront([main] { return main->isActive(); });
    QObject::connect(&backend, &Backend::wanted, &app, bringUp);
    const auto obey = [&backend, bringUp](const QString &message) {
        if (message == "listen") {
            bringUp();
            backend.toggleListening();
        } else if (message.startsWith("run ")) {
            backend.run(message.mid(4));
            bringUp();
        } else if (message == "show") {
            bringUp();
        }
    };
    QLocalServer remote;
    if (!looking) {
        remote.setSocketOptions(QLocalServer::UserAccessOption);
        QLocalServer::removeServer(socketPath()); // Left behind by a crash: nobody answered it above.
        remote.listen(socketPath());
        QObject::connect(&remote, &QLocalServer::newConnection, &app, [&remote, obey] {
            QLocalSocket *caller = remote.nextPendingConnection();
            QObject::connect(caller, &QLocalSocket::disconnected, caller, [caller, obey] {
                obey(QString::fromUtf8(caller->readAll()));
                caller->deleteLater();
            });
        });
    }
    if (looking)
        main->show();
    else
        obey(message);

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::exit(0);
        });
    }

    return app.exec();
}
