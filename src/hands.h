#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <functional>

// What came back from doing something.
struct Outcome {
    QString text;
    QByteArray image; // base64
    QString imageType;
    bool failed = false;
    bool sure = false; // whether it is known to have done just what was asked
    QString relay = {}; // an answer from elsewhere that is for the user as it is
};
using Done = std::function<void(const Outcome &)>;

// Whatever moves the mouse and presses the keys. Tests use a fake.
class Hands : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;
    virtual void call(const QString &tool, const QJsonObject &arguments, Done done) = 0;
    // Whether the screen is locked, when nothing may be typed or pressed.
    virtual void locked(std::function<void(bool)> done) = 0;
    // The addresses of the open windows, the last one used first.
    virtual void recent(std::function<void(const QStringList &)> done) { done({}); }
    // Puts a floating window above the others, which focusing it doesn't.
    virtual void raise(const QString &, std::function<void(bool worked)> then) { then(true); }
    // Called when a command is likely, so the first one doesn't wait for anything to start.
    virtual void getReady() {}
};

// hypruse, run as its own process and spoken to over the Model Context
// Protocol. It starts once the window is opened, or with the first command, and ends with the app.
class Hypruse : public Hands {
    Q_OBJECT

public:
    explicit Hypruse(QObject *parent = nullptr, const QString &program = "hypruse");
    ~Hypruse() override;
    void call(const QString &tool, const QJsonObject &arguments, Done done) override;
    void locked(std::function<void(bool)> done) override;
    void recent(std::function<void(const QStringList &)> done) override;
    void raise(const QString &window, std::function<void(bool)> then) override;
    void getReady() override;
    static bool installed();

    // Most apps only list their controls while the desktop's accessibility switch is
    // on, and it is off again after every login. Without it there are only pictures.
    void setAppsDescribe(bool on);
    void askAppsToDescribe(bool on);

private:
    void start();
    void read();
    void fail(const QString &why);
    void send(const QJsonObject &message);
    void hyprctl(const QStringList &arguments, std::function<void(const QByteArray &)> done);

    QString m_program;
    QProcess m_process;
    QHash<int, Done> m_waiting;
    int m_lastId = 0;
    bool m_appsDescribe = true;
};
