#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QObject>
#include <QPoint>
#include <functional>
#include <optional>

// Keeps the window at the top of the screen, under any bar. A Wayland window
// can't place itself, so Hyprland is asked to. Elsewhere it opens where the desktop puts it.
class Dock : public QObject {
    Q_OBJECT
    // How round it is, or -1 for corners that match the other windows.
    Q_PROPERTY(int rounding READ rounding NOTIFY changed)

public:
    // The width of the window, which never changes.
    static constexpr int width = 480;

    // Tests pass a fake hyprctl.
    explicit Dock(QObject *parent = nullptr, const QString &hyprctl = {});

    int rounding() const { return m_rounding; }

    // Call before the window opens. `open` is called once it has a place to open in, and must show it.
    void prepare(std::function<void()> open);
    // Call when an open window changed its height by this much, always an even number. Hyprland resizes
    // around the middle, so this puts the top edge back.
    Q_INVOKABLE void grew(int by);

    // The top middle of the focused screen, measured from its corner, in Hyprland's units.
    struct Place {
        QPoint local, global;
    };
    static std::optional<Place> place(const QJsonArray &monitors);

signals:
    void changed();

private:
    void ask(const QStringList &arguments, std::function<void(const QByteArray &)> done, int patience = 2000);
    void move(const QPoint &to, bool relative, std::function<void()> done = {});
    void shift();

    QString m_hyprctl;
    std::optional<Place> m_place; // where it opened last
    int m_rounding;
    int m_shift = 0; // still to be moved
    bool m_shifting = false;
};
