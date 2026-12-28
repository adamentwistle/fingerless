#include "voice.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <signal.h>

Voice::Voice(QObject *parent) : QObject(parent) {
    m_file = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/fingerless-command.wav";
    m_longest.setSingleShot(true);
    m_longest.setInterval(60000);
    connect(&m_longest, &QTimer::timeout, this, &Voice::stop);
    // Superwhisper hands a file over and says nothing when it is done, so this is the only way to know.
    m_poll.setInterval(120);
    connect(&m_poll, &QTimer::timeout, this, &Voice::check);
    connect(&m_recorder, &QProcess::finished, this, [this] {
        if (m_state == Hearing)
            transcribe();
        else if (m_state == Listening)
            fail(tr("The microphone stopped by itself. Check that one is connected."));
    });
    connect(&m_recorder, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            fail(tr("pw-record isn't installed, so I can't listen."));
    });
}

Voice::~Voice() {
    m_recorder.disconnect(this);
    if (m_recorder.state() != QProcess::NotRunning) {
        m_recorder.terminate();
        m_recorder.waitForFinished(500);
    }
    QFile::remove(m_file);
}

bool Voice::installed() {
    return !QStandardPaths::findExecutable("superwhisper").isEmpty() && !QStandardPaths::findExecutable("pw-record").isEmpty();
}

// What "pactl -f json list sources" says. Listening in on a speaker isn't a microphone, and
// neither is an empty socket.
bool Voice::microphoneIn(const QByteArray &sources) {
    const auto json = QJsonDocument::fromJson(sources);
    if (!json.isArray())
        return true;
    for (const auto &value : json.array()) {
        const QJsonObject source = value.toObject();
        if (source["name"].toString().endsWith(".monitor") || source["properties"].toObject()["device.class"] == "monitor")
            continue;
        const QJsonArray ports = source["ports"].toArray();
        bool usable = ports.isEmpty();
        for (const auto &port : ports)
            usable = usable || port.toObject()["availability"] != "not available";
        if (usable)
            return true;
    }
    return false;
}

void Voice::lookForMicrophone() {
    if (!installed())
        return;
    auto *ask = new QProcess(this);
    connect(ask, &QProcess::errorOccurred, ask, &QObject::deleteLater);
    connect(ask, &QProcess::finished, this, [this, ask] {
        ask->deleteLater();
        const bool found = microphoneIn(ask->readAllStandardOutput());
        if (found == m_microphone)
            return;
        m_microphone = found;
        emit changed();
    });
    ask->start("pactl", {"-f", "json", "list", "sources"});
}

void Voice::set(State state) {
    m_state = state;
    emit changed();
}

void Voice::start() {
    if (m_state != Idle || m_recorder.state() != QProcess::NotRunning)
        return;
    ++m_round;
    // Only this user may read it, from the first byte.
    QFile file(m_file);
    if (file.open(QIODevice::WriteOnly))
        file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    file.close();
    set(Listening);
    m_recorder.start("pw-record", {"--rate", "16000", "--channels", "1", "--format", "s16", m_file});
    m_longest.start();
}

void Voice::stop() {
    if (m_state != Listening)
        return;
    m_longest.stop();
    set(Hearing);
    ::kill(pid_t(m_recorder.processId()), SIGINT); // It finishes the file on an interrupt.
}

void Voice::cancel() {
    if (m_state == Idle)
        return;
    ++m_round;
    m_longest.stop();
    m_poll.stop();
    set(Idle);
    if (m_recorder.state() != QProcess::NotRunning)
        m_recorder.terminate();
    QFile::remove(m_file);
}

void Voice::fail(const QString &why) {
    cancel();
    emit failed(why);
}

void Voice::transcribe() {
    auto *ask = new QProcess(this);
    connect(ask, &QProcess::finished, this, [this, ask, round = m_round](int code) {
        ask->deleteLater();
        if (round != m_round)
            return;
        const auto reply = QJsonDocument::fromJson(ask->readAllStandardOutput()).object();
        if (code != 0 || !reply["ok"].toBool())
            return fail(tr("Superwhisper couldn't take the recording. Is it running?"));
        m_session = reply["session_id"].toInt();
        m_waited.start();
        m_poll.start();
    });
    connect(ask, &QProcess::errorOccurred, this, [this, ask](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        ask->deleteLater();
        fail(tr("Superwhisper isn't installed, so I can't hear commands. You can still type them."));
    });
    ask->start("superwhisper", {"transcribe", m_file});
}

void Voice::check() {
    if (m_waited.elapsed() > 30000)
        return fail(tr("Superwhisper took too long. Try again."));
    auto *ask = new QProcess(this);
    connect(ask, &QProcess::finished, this, [this, ask, round = m_round] {
        ask->deleteLater();
        if (round != m_round || m_state != Hearing)
            return;
        const auto status = QJsonDocument::fromJson(ask->readAllStandardOutput()).object();
        const auto last = status["last"].toObject();
        if (last["session_id"].toInt(-1) != m_session) {
            // Silence never becomes a result, so idle again without one means nothing was said.
            if (status["phase"].toString() == "idle" && m_waited.elapsed() > 4000)
                fail(tr("I didn't catch that."));
            return;
        }
        const QString text = last["text"].toString().trimmed();
        cancel();
        if (text.isEmpty())
            emit failed(tr("I didn't catch that."));
        else
            emit heard(text);
    });
    ask->start("superwhisper", {"status"});
}
