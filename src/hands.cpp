#include "hands.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QTimer>

namespace {
constexpr int kPatience = 75000; // hypruse's own longest wait is 60 s.
}

Hypruse::Hypruse(QObject *parent, const QString &program) : Hands(parent), m_program(program) {
    auto environment = QProcessEnvironment::systemEnvironment();
    // Never type into a password field, not even in an ordinary window.
    environment.insert("HYPRUSE_AUTH_GUARD", "strict");
    environment.insert("HYPRUSE_SCREENSHOT_MODE", "inline");
    m_process.setProcessEnvironment(environment);
    m_process.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &Hypruse::read);
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        fail(error == QProcess::FailedToStart ? tr("hypruse isn't installed. It is what presses and types for Fingerless.")
                                              : tr("hypruse stopped working. Try again."));
    });
    connect(&m_process, &QProcess::finished, this, [this] { fail(tr("hypruse stopped working. Try again.")); });
}

Hypruse::~Hypruse() {
    m_waiting.clear();
    m_process.disconnect(this);
    if (m_process.state() == QProcess::NotRunning)
        return;
    // Its shutdown lets go of any button it is holding.
    m_process.terminate();
    if (!m_process.waitForFinished(1500))
        m_process.kill();
}

bool Hypruse::installed() { return !QStandardPaths::findExecutable("hypruse").isEmpty(); }

void Hypruse::start() {
    if (m_process.state() != QProcess::NotRunning)
        return;
    if (m_appsDescribe) {
        askAppsToDescribe(true);
        // Slack and other apps built on Chromium only look when they start, so those opened from here are told then.
        auto environment = m_process.processEnvironment();
        environment.insert("HYPRUSE_LAUNCH_A11Y", "1");
        m_process.setProcessEnvironment(environment);
    }
    m_process.start(m_program, QStringList());
    send({{"jsonrpc", "2.0"},
          {"id", ++m_lastId},
          {"method", "initialize"},
          {"params", QJsonObject{{"protocolVersion", "2025-06-18"},
                                 {"capabilities", QJsonObject()},
                                 {"clientInfo", QJsonObject{{"name", "fingerless"}, {"version", QCoreApplication::applicationVersion()}}}}}});
    send({{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}});
}

void Hypruse::setAppsDescribe(bool on) { m_appsDescribe = on; }

void Hypruse::askAppsToDescribe(bool on) {
    QProcess switcher;
    switcher.setProgram(m_program);
    switcher.setArguments({"a11y", on ? "on" : "off"});
    switcher.setStandardOutputFile(QProcess::nullDevice());
    switcher.setStandardErrorFile(QProcess::nullDevice());
    switcher.startDetached();
}

void Hypruse::send(const QJsonObject &message) {
    m_process.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
}

void Hypruse::call(const QString &tool, const QJsonObject &arguments, Done done) {
    start();
    if (m_process.state() == QProcess::NotRunning) {
        QTimer::singleShot(0, this, [this, done] {
            done({tr("hypruse isn't installed. It is what presses and types for Fingerless."), {}, {}, true});
        });
        return;
    }
    const int id = ++m_lastId;
    m_waiting.insert(id, std::move(done));
    send({{"jsonrpc", "2.0"},
          {"id", id},
          {"method", "tools/call"},
          {"params", QJsonObject{{"name", tool}, {"arguments", arguments}}}});
    QTimer::singleShot(kPatience, this, [this, id] {
        if (const Done late = m_waiting.take(id))
            late({"That took too long, so it may or may not have happened. Look before trying again.", {}, {}, true});
    });
}

void Hypruse::read() {
    while (m_process.canReadLine()) {
        const QJsonObject message = QJsonDocument::fromJson(m_process.readLine()).object();
        const Done done = m_waiting.take(message.value("id").toInt(-1));
        if (!done)
            continue;
        Outcome outcome;
        if (message.contains("error")) {
            outcome.failed = true;
            outcome.text = message["error"].toObject()["message"].toString();
        }
        const QJsonObject result = message["result"].toObject();
        outcome.failed = outcome.failed || result["isError"].toBool();
        QStringList texts;
        for (const auto &value : result["content"].toArray()) {
            const QJsonObject part = value.toObject();
            if (part["type"] == "image") {
                outcome.image = part["data"].toString().toLatin1();
                outcome.imageType = part["mimeType"].toString();
            } else {
                texts << part["text"].toString();
            }
        }
        if (!texts.isEmpty())
            outcome.text = texts.join('\n');
        done(outcome);
    }
}

void Hypruse::fail(const QString &why) {
    const auto waiting = std::exchange(m_waiting, {});
    for (const Done &done : waiting)
        done({why, {}, {}, true});
}

void Hypruse::locked(std::function<void(bool)> done) {
    auto *ask = new QProcess(this);
    connect(ask, &QProcess::finished, this, [ask, done] {
        const auto reply = QJsonDocument::fromJson(ask->readAllStandardOutput()).object();
        ask->deleteLater();
        // Not knowing counts as locked: typing into a lock screen is worse than stopping.
        done(reply["locked"].toBool(true));
    });
    connect(ask, &QProcess::errorOccurred, this, [ask, done](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        ask->deleteLater();
        done(true);
    });
    ask->start("hyprctl", {"-j", "locked"});
}
