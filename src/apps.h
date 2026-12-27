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
    QString windowClass; // what its windows call themselves
};

QVector<App> all(const QStringList &folders = {});

// The closest match by name, or an empty command.
App find(const QString &name, const QVector<App> &apps);

// Apps built on Chromium, such as Slack, only list their controls when they are
// started with a flag for it. This adds it to those, and leaves every other command alone.
QString listingControls(const QString &command);

} // namespace Apps
