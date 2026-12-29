#include "dock.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <utility>

namespace {

constexpr int roundness = 28, gap = 8;
// The window waits for its place, but not for long. A move that is given up on leaves it in the wrong one, so that gets longer.
constexpr int unhurried = 10000;

} // namespace

Dock::Dock(QObject *parent, const QString &hyprctl)
    : QObject(parent),
      m_hyprctl(!hyprctl.isEmpty()                                            ? hyprctl
                : !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE") ? QStandardPaths::findExecutable("hyprctl")
                                                                              : QString()),
      // Hyprland draws its own border around the window, so the corners stay its own until it agrees to round ones.
      m_rounding(m_hyprctl.isEmpty() ? roundness : -1) {}

// Nothing comes back when hyprctl couldn't be run or took too long.
void Dock::ask(const QStringList &arguments, std::function<void(const QByteArray &)> done, int patience) {
    auto *process = new QProcess(this);
    connect(process, &QProcess::finished, this, [process, done] {
        process->deleteLater();
        done(process->readAllStandardOutput().trimmed());
    });
    connect(process, &QProcess::errorOccurred, this, [process, done](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        process->deleteLater();
        done({});
    });
    QTimer::singleShot(patience, process, &QProcess::kill);
    process->start(m_hyprctl, arguments);
}

std::optional<Dock::Place> Dock::place(const QJsonArray &monitors) {
    for (const auto &value : monitors) {
        const QJsonObject monitor = value.toObject();
        const double scale = monitor["scale"].toDouble();
        if (!monitor["focused"].toBool() || scale <= 0)
            continue;
        // The size is in the screen's own pixels and as it is built, before it was turned or scaled.
        const bool turned = monitor["transform"].toInt() % 2 == 1;
        const double across = monitor[turned ? "height" : "width"].toDouble() / scale;
        const QPoint local(qRound((across - width) / 2), monitor["reserved"].toArray().at(1).toInt() + gap);
        return Place{local, local + QPoint(monitor["x"].toInt(), monitor["y"].toInt())};
    }
    return {};
}

void Dock::prepare(std::function<void()> open) {
    if (m_hyprctl.isEmpty())
        return open();
    ask({"-j", "monitors"}, [this, open](const QByteArray &reply) {
        // Too busy to say, it most likely still has the screen it had.
        const auto spot = reply.isEmpty() ? m_place : place(QJsonDocument::fromJson(reply).array());
        if (!spot)
            return open();
        m_place = spot;
        // A rule for this window alone, so it opens in its place instead of jumping there. It is kept in memory
        // only. A reload of the configuration drops it without a word, so it is given again every time.
        // The block keeps the answer to "ok", where a bare call would be answered with the rule.
        const QString rule = QString("do hl.window_rule({ name = 'fingerless-dock', match = { class = '^fingerless$' }, float = true, "
                                     "move = '%1 %2', rounding = %3, border_size = 0, animation = 'slide top' }) end")
                                 .arg(spot->local.x()).arg(spot->local.y()).arg(roundness);
        ask({"eval", rule}, [this, open, spot](const QByteArray &answer) {
            const bool agreed = answer == "ok";
            // No answer in time says nothing about what it can do.
            if (const int rounding = agreed ? roundness : answer.isEmpty() ? m_rounding : -1; rounding != m_rounding) {
                m_rounding = rounding;
                emit changed();
            }
            open();
            // An older Hyprland has no such rules, but can still move it once it is there.
            if (!agreed)
                QTimer::singleShot(100, this, [this, spot] { move(spot->global, false); });
        });
    });
}

void Dock::move(const QPoint &to, bool relative, std::function<void()> done) {
    const QString window = QString("pid:%1").arg(QCoreApplication::applicationPid());
    ask({"dispatch", QString("hl.dsp.window.move({ x = %1, y = %2, relative = %3, window = '%4' })").arg(to.x()).arg(to.y()).arg(relative ? "true" : "false", window)},
        [=, this](const QByteArray &reply) {
            const auto finish = [done](const QByteArray &) {
                if (done)
                    done();
            };
            if (reply == "ok" || reply.isEmpty())
                return finish({});
            // How Hyprland was told before its configuration moved to Lua.
            ask({"dispatch", "movewindowpixel", QString("%1%2 %3,%4").arg(relative ? "" : "exact ").arg(to.x()).arg(to.y()).arg(window)}, finish, unhurried);
        }, unhurried);
}

void Dock::grew(int by) {
    if (m_hyprctl.isEmpty())
        return;
    m_shift += by / 2;
    if (!m_shifting)
        shift();
}

// One move at a time, with whatever came up during the last one added together.
void Dock::shift() {
    const int down = std::exchange(m_shift, 0);
    m_shifting = down != 0;
    if (m_shifting)
        move({0, down}, true, [this] { shift(); });
}
