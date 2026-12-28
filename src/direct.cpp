#include "direct.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>

namespace {

const QString kSink = "@DEFAULT_AUDIO_SINK@", kPlayer = "org.mpris.MediaPlayer2.Player";

Outcome bad(const QString &why) { return {why, {}, {}, true}; }

Outcome sure(const QString &what, bool certain = true) {
    Outcome outcome{what, {}, {}, false};
    outcome.sure = certain;
    return outcome;
}

void wpctl(QObject *parent, const QStringList &arguments, std::function<void(bool, const QString &)> done) {
    auto *process = new QProcess(parent);
    QObject::connect(process, &QProcess::finished, parent, [process, done](int code) {
        process->deleteLater();
        done(code == 0, QString::fromUtf8(process->readAllStandardOutput()));
    });
    QObject::connect(process, &QProcess::errorOccurred, parent, [process, done](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        process->deleteLater();
        done(false, {});
    });
    process->start("wpctl", arguments);
}

void volume(QObject *parent, const QString &value, Done done) {
    const QStringList arguments = Direct::volumeArguments(value);
    if (arguments.isEmpty())
        return done(bad("For volume, value is 0 to 100, up, down, mute or unmute."));
    const auto check = [parent, done] {
        wpctl(parent, {"get-volume", kSink}, [done](bool worked, const QString &reply) {
            const auto words = Direct::volumeInWords(reply);
            done(worked && words ? sure(*words) : bad("The volume couldn't be read."));
        });
    };
    wpctl(parent, arguments, [parent, arguments, done, check](bool worked, const QString &) {
        if (!worked)
            return done(bad("The volume couldn't be changed here."));
        // Asking for a volume means wanting to hear it.
        if (arguments.first() == "set-volume")
            return wpctl(parent, {"set-mute", kSink, "0"}, [check](bool, const QString &) { check(); });
        check();
    });
}

QString status(const QString &player) {
    QDBusInterface properties(player, "/org/mpris/MediaPlayer2", "org.freedesktop.DBus.Properties");
    properties.setTimeout(500);
    return properties.call("Get", kPlayer, "PlaybackStatus").arguments().value(0).value<QDBusVariant>().variant().toString();
}

void media(QObject *parent, const QString &value, Done done) {
    static const QHash<QString, QString> methods{{"play", "Play"}, {"pause", "Pause"}, {"next", "Next"}, {"previous", "Previous"}};
    if (!methods.contains(value))
        return done(bad("For media, value is play, pause, next or previous."));
    QStringList playing, resting;
    for (const QString &name : QDBusConnection::sessionBus().interface()->registeredServiceNames().value())
        if (name.startsWith("org.mpris.MediaPlayer2."))
            (status(name) == "Playing" ? playing : resting) << name;
    const QStringList fits = value == "play" && playing.isEmpty() ? resting : playing;
    if (fits.isEmpty())
        return done(sure(value == "play" ? "Nothing is open that can play. Open the app the user wants and start it there." : "Nothing is playing.", false));
    if (value == "play" && !playing.isEmpty())
        return done(sure("Something is playing already."));
    // Pausing means quiet, whatever it comes from. Anything else is for one player.
    for (const QString &player : value == "pause" ? fits : fits.mid(0, 1))
        QDBusConnection::sessionBus().send(QDBusMessage::createMethodCall(player, "/org/mpris/MediaPlayer2", kPlayer, methods[value]));
    QTimer::singleShot(400, parent, [fits, value, done] {
        const bool on = status(fits.first()) == "Playing";
        if (value == "pause")
            return done(on ? bad("It is still playing.") : sure("Paused."));
        done(on ? sure("It is playing.") : sure("It didn't start playing. Open the app and start it there.", false));
    });
}

} // namespace

namespace Direct {

QStringList volumeArguments(const QString &value) {
    const QString asked = value.trimmed().toLower().remove('%').trimmed();
    if (asked == "mute" || asked == "unmute")
        return {"set-mute", kSink, asked == "mute" ? "1" : "0"};
    if (asked == "up" || asked == "down")
        return {"set-volume", "-l", "1.0", kSink, asked == "up" ? "10%+" : "10%-"};
    bool number = false;
    const int percent = asked.toInt(&number);
    if (!number || percent < 0 || percent > 100)
        return {};
    return {"set-volume", kSink, QString::number(percent) + "%"};
}

std::optional<QString> volumeInWords(const QString &reply) {
    static const QRegularExpression volume("Volume: ([0-9.]+)( \\[MUTED\\])?");
    const auto match = volume.match(reply);
    if (!match.hasMatch())
        return {};
    const int percent = qRound(match.captured(1).toDouble() * 100);
    return match.captured(2).isEmpty() ? QString("The volume is %1%.").arg(percent) : QString("The sound is muted.");
}

void control(QObject *parent, const QString &what, const QString &value, Done done) {
    if (what == "volume")
        return volume(parent, value, std::move(done));
    if (what == "media")
        return media(parent, value.trimmed().toLower(), std::move(done));
    done(bad("Unknown control “" + what + "”. Use volume or media."));
}

} // namespace Direct
