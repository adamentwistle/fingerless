#include "apps.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>

namespace Apps {

QVector<App> all(const QStringList &given) {
    const QStringList folders = given.isEmpty() ? QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation) : given;
    QVector<App> found;
    QSet<QString> seen; // The user's own entry hides the system's with the same file name.
    for (const QString &folder : folders) {
        for (const QFileInfo &info : QDir(folder).entryInfoList({"*.desktop"}, QDir::Files)) {
            if (seen.contains(info.fileName()))
                continue;
            seen << info.fileName();
            QFile file(info.filePath());
            if (!file.open(QIODevice::ReadOnly))
                continue;
            App app;
            bool main = false, hidden = false, terminal = false;
            while (!file.atEnd()) {
                const QString line = QString::fromUtf8(file.readLine()).trimmed();
                if (line.startsWith('[')) {
                    main = line == "[Desktop Entry]";
                    continue;
                }
                if (!main)
                    continue;
                const QString key = line.section('=', 0, 0).trimmed(), value = line.section('=', 1).trimmed();
                if (key == "Name")
                    app.name = value;
                else if (key == "Exec")
                    app.command = value;
                else if (key == "NoDisplay" || key == "Hidden")
                    hidden = hidden || value == "true";
                else if (key == "Terminal")
                    terminal = value == "true";
            }
            if (hidden || app.name.isEmpty() || app.command.isEmpty() || info.fileName() == "fingerless.desktop")
                continue;
            // Placeholders for files to open, which there are none of.
            static const QRegularExpression placeholder("\\s*(\"%[a-zA-Z]\"|%[fFuUdDnNickvm])");
            app.command.remove(placeholder).replace("%%", "%");
            if (terminal)
                app.command.prepend("xdg-terminal-exec ");
            found << app;
        }
    }
    return found;
}

App find(const QString &name, const QVector<App> &apps) {
    const QString wanted = name.trimmed().toLower();
    if (wanted.isEmpty())
        return {};
    for (const App &app : apps)
        if (app.name.toLower() == wanted)
            return app;
    // Only one app may fit a partial name: guessing opens the wrong thing.
    App match;
    for (const App &app : apps) {
        if (!app.name.toLower().contains(wanted))
            continue;
        if (!match.name.isEmpty())
            return {};
        match = app;
    }
    return match;
}

} // namespace Apps
