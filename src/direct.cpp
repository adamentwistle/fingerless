#include "direct.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDir>
#include <QFileInfo>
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

QVariant about(const QString &player, const QString &what) {
    QDBusInterface properties(player, "/org/mpris/MediaPlayer2", "org.freedesktop.DBus.Properties");
    properties.setTimeout(500);
    return properties.call("Get", kPlayer, what).arguments().value(0).value<QDBusVariant>().variant();
}

QString status(const QString &player) { return about(player, "PlaybackStatus").toString(); }

// Enough to tell one song from another.
QString track(const QString &player) {
    const auto all = qdbus_cast<QVariantMap>(about(player, "Metadata").value<QDBusArgument>());
    return all["mpris:trackid"].value<QDBusObjectPath>().path() + all["mpris:trackid"].toString() + '\n' + all["xesam:title"].toString() + '\n' + all["xesam:url"].toString();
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
        return done(sure("Something is playing already, which may not be what the user means.", false));
    const QString before = track(fits.first());
    // Pausing means quiet, whatever it comes from. Anything else is for one player.
    for (const QString &player : value == "pause" ? fits : fits.mid(0, 1))
        QDBusConnection::sessionBus().send(QDBusMessage::createMethodCall(player, "/org/mpris/MediaPlayer2", kPlayer, methods[value]));
    QTimer::singleShot(value == "pause" ? 300 : 700, parent, [fits, value, before, done] {
        if (value == "pause") {
            for (const QString &player : fits)
                if (status(player) == "Playing")
                    return done(bad("Something is still playing."));
            return done(sure("Paused."));
        }
        const bool on = status(fits.first()) == "Playing";
        if (value == "play")
            return done(on ? sure("It is playing.") : sure("It didn't start playing. Open the app and start it there.", false));
        const bool moved = track(fits.first()) != before;
        done(moved ? sure("It moved to another one.") : sure("It was asked to, but doesn't say that it moved.", false));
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

QString folder(const QString &path, const QString &home) {
    QString wanted = path.trimmed();
    if (wanted.isEmpty())
        return {};
    if (wanted == "~" || wanted.startsWith("~/"))
        wanted = home + wanted.mid(1);
    const QFileInfo info(QDir::isAbsolutePath(wanted) ? wanted : home + '/' + wanted);
    const QString real = info.canonicalFilePath(), root = QFileInfo(home).canonicalFilePath();
    return info.isDir() && !root.isEmpty() && (real == root || real.startsWith(root + '/')) ? real : QString();
}

void control(QObject *parent, const QString &what, const QString &value, Done done) {
    if (what == "volume")
        return volume(parent, value, std::move(done));
    if (what == "media")
        return media(parent, value.trimmed().toLower(), std::move(done));
    done(bad("Unknown control “" + what + "”. Use volume or media."));
}

} // namespace Direct
