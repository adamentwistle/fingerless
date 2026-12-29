#include "instant.h"

#include <QRegularExpression>
#include <QSet>

namespace Instant {

std::optional<Wish> read(const QString &command) {
    static const QRegularExpression before("^(?:(?:hey|please|can you|could you|would you)[, ]+)+", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression after("(?:[, ]+(?:please|for me|now|thanks|thank you))*[.!?\\s]*$", QRegularExpression::CaseInsensitiveOption);
    const QString said = command.simplified().remove(before).remove(after);

    const auto whole = [&said](const char *pattern) {
        return QRegularExpression(QRegularExpression::anchoredPattern(pattern), QRegularExpression::CaseInsensitiveOption).match(said);
    };
    // “Mute” and “turn it down” alone could be about a call or a player, so the sound has to be named.
    static const auto percent = [](const QRegularExpressionMatch &match) { return match.captured("to").toInt() <= 100; };
    if (const auto match = whole("(?:(?:turn|set|put) (?:the |my )?(?:volume|sound)(?: up| down)?(?: to| at)?|(?:the )?volume(?: to| at)?) (?<to>\\d{1,3}) ?(?:%|percent)?"); match.hasMatch() && percent(match))
        return Wish{Wish::Volume, match.captured("to")};
    if (const auto match = whole("(?:turn (?:the |my )?(?:volume|sound) (?<a>up|down)|turn (?<b>up|down) (?:the |my )?(?:volume|sound)|volume (?<c>up|down))"); match.hasMatch())
        return Wish{Wish::Volume, (match.captured("a") + match.captured("b") + match.captured("c")).toLower()};
    if (const auto match = whole("(?<what>mute|unmute) (?:the |my )?(?:sound|volume|computer|speakers)"); match.hasMatch())
        return Wish{Wish::Volume, match.captured("what").toLower()};

    if (whole("pause (?:the |this |my )?(?:music|song|track|video|playback)").hasMatch())
        return Wish{Wish::Media, "pause"};
    if (whole("(?:resume|unpause) (?:the |this |my )?(?:music|song|track|video|playback)").hasMatch())
        return Wish{Wish::Media, "play"};
    if (whole("(?:skip (?:the |this )?|(?:play )?(?:the )?next )(?:song|track)").hasMatch())
        return Wish{Wish::Media, "next"};
    if (whole("(?:play |go back to )?(?:the )?previous (?:song|track)").hasMatch())
        return Wish{Wish::Media, "previous"};

    if (const auto match = whole("(?:open(?: up)?|launch|start|switch to|go to) (?<what>.{1,80})"); match.hasMatch())
        return Wish{Wish::Open, match.captured("what").trimmed()};
    return {};
}

Apps::App app(const QString &said, const QVector<Apps::App> &apps) {
    static const QRegularExpression around("^(?:the|my) | app$");
    static const QRegularExpression maker("^(?:google|mozilla|microsoft|gnome) ");
    const auto plain = [](const QString &name) { return name.simplified().toLower(); };
    const QString wanted = plain(said), bare = QString(wanted).remove(around);
    for (const QString &name : {wanted, bare})
        for (const Apps::App &one : apps)
            if (plain(one.name) == name)
                return one;
    Apps::App match;
    for (const Apps::App &one : apps) {
        if (plain(one.name).remove(maker) != bare)
            continue;
        if (!match.name.isEmpty())
            return {};
        match = one;
    }
    return match;
}

QString folder(const QString &said) {
    // Music and the desktop are other things as well.
    static const QRegularExpression named("^(?:(?:the |my )?(downloads|documents|pictures|videos)(?: folder)?|(?:the |my )?(music|desktop) folder)$");
    const auto match = named.match(said.toLower());
    if (!match.hasMatch())
        return {};
    const QString name = match.captured(1) + match.captured(2);
    return "~/" + name.left(1).toUpper() + name.mid(1);
}

QString address(const QString &said) {
    // Endings such as .md and .sh are files' too, so only those that aren't are taken without https in front.
    static const QRegularExpression site("^(?:https?://\\S+|(?:[a-z0-9-]+\\.)+(?:com|org|net|edu|gov|io|dev|ai|co|uk|eu|tv)(?:/\\S*)?)$", QRegularExpression::CaseInsensitiveOption);
    return site.match(said).hasMatch() ? said : QString();
}

} // namespace Instant
