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
};

// hypruse, run as its own process and spoken to over the Model Context
// Protocol. It starts with the first command and ends with the app.
class Hypruse : public Hands {
    Q_OBJECT

public:
    explicit Hypruse(QObject *parent = nullptr, const QString &program = "hypruse");
    ~Hypruse() override;
    void call(const QString &tool, const QJsonObject &arguments, Done done) override;
    void locked(std::function<void(bool)> done) override;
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

    QString m_program;
    QProcess m_process;
    QHash<int, Done> m_waiting;
    int m_lastId = 0;
    bool m_appsDescribe = true;
};
