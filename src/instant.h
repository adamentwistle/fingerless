#pragma once

#include <QString>
#include <QVector>
#include <optional>

#include "apps.h"

// The few commands that only mean one thing, such as “open the calculator” or “pause the music”. They are
// carried out on the spot, because asking the model costs seconds and it would do just the same.
// Anything with more to it, or with any doubt about it, goes to the model.
namespace Instant {

struct Wish {
    enum Kind { Open, Volume, Media } kind = Open;
    QString value; // what to open as it was said, or what Direct::control takes
};
std::optional<Wish> read(const QString &command);

// The app with just that name, give or take its maker's. Part of a name could be another app's.
Apps::App app(const QString &said, const QVector<Apps::App> &apps);
// One of the usual folders at home, as a path for Direct::folder. Empty if it isn't one.
QString folder(const QString &said);
// A web address that can't be a file's name. Empty if it isn't one.
QString address(const QString &said);

} // namespace Instant
