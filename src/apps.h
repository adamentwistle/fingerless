#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

// The apps installed on this computer, from their launcher entries. Only
// these can be opened, so the model can never pass a command of its own.
namespace Apps {

struct App {
    QString name;
    QString command;
};

QVector<App> all(const QStringList &folders = {});

// The closest match by name, or an empty command.
App find(const QString &name, const QVector<App> &apps);

} // namespace Apps
