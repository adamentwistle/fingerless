#pragma once

#include <QString>
#include <optional>

#include "hands.h"

class QObject;

// What the desktop does when asked, with no window to press it in: the volume,
// and whatever is playing music or a video.
namespace Direct {

// What wpctl is told for a volume: a percentage, up, down, mute or unmute. Empty for anything else.
QStringList volumeArguments(const QString &value);
// "Volume: 0.30 [MUTED]" in words, or nothing if it isn't that.
std::optional<QString> volumeInWords(const QString &reply);

void control(QObject *parent, const QString &what, const QString &value, Done done);

} // namespace Direct
