#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QTimer>

// Records one spoken command and has Superwhisper, Omarchy's dictation, turn
// it into text. The recording lives in memory and is deleted straight after.
class Voice : public QObject {
    Q_OBJECT

public:
    enum State { Idle, Listening, Hearing };

    explicit Voice(QObject *parent = nullptr);
    ~Voice() override;
    static bool installed();
    // Whether anything is plugged in to speak into. It asks each time, since that changes.
    void lookForMicrophone();
    bool microphone() const { return m_microphone; }
    static bool microphoneIn(const QByteArray &sources);
    State state() const { return m_state; }

    void start();
    void stop(); // and hear what was said
    void cancel();

signals:
    void changed();
    void heard(const QString &text);
    void failed(const QString &why);

private:
    void set(State state);
    void transcribe();
    void check();
    void fail(const QString &why);

    State m_state = Idle;
    bool m_microphone = true; // until something says otherwise
    QProcess m_recorder;
    QTimer m_longest, m_poll;
    QElapsedTimer m_waited;
    QString m_file;
    int m_session = 0;
    int m_round = 0;
};
