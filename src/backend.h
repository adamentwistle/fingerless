#pragma once

#include <QColor>
#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>
#include <QVariantList>

#include "agent.h"
#include "brain.h"
#include "history.h"
#include "phone.h"
#include "server.h"
#include "store.h"
#include "voice.h"

// Everything the window shows and can ask for.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString saying READ saying NOTIFY sayingChanged)
    Q_PROPERTY(QAbstractItemModel *log READ log CONSTANT)
    Q_PROPERTY(double began READ began NOTIFY logChanged)
    Q_PROPERTY(QVariantMap question READ question NOTIFY logChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY logChanged)
    Q_PROPERTY(bool listening READ listening NOTIFY voiceChanged)
    Q_PROPERTY(bool hearing READ hearing NOTIFY voiceChanged)
    Q_PROPERTY(bool canListen READ canListen NOTIFY voiceChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)
    Q_PROPERTY(QString missing READ missing NOTIFY settingsChanged)
    Q_PROPERTY(QString provider READ provider NOTIFY settingsChanged)
    Q_PROPERTY(QString server READ server NOTIFY settingsChanged)
    Q_PROPERTY(QString model READ model NOTIFY settingsChanged)
    Q_PROPERTY(QStringList models READ models NOTIFY settingsChanged)
    Q_PROPERTY(bool hasKey READ hasKey NOTIFY settingsChanged)
    Q_PROPERTY(bool startsAtLogin READ startsAtLogin NOTIFY settingsChanged)
    Q_PROPERTY(bool appsDescribe READ appsDescribe NOTIFY settingsChanged)
    Q_PROPERTY(QString phoneName READ phoneName NOTIFY phoneChanged)
    Q_PROPERTY(bool phoneMayUse READ phoneMayUse NOTIFY phoneChanged)
    Q_PROPERTY(QString phoneMessage READ phoneMessage NOTIFY phoneChanged)
    Q_PROPERTY(QString pairingCode READ pairingCode NOTIFY phoneChanged)
    Q_PROPERTY(QVariantList phones READ phones NOTIFY phoneChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY phoneChanged)

public:
    // Tests pass a settings file, fake hands and a fake brain, and stay off the network.
    explicit Backend(Hands *hands = nullptr, Brain *brain = nullptr, const QString &settings = {}, QObject *parent = nullptr);

    QAbstractItemModel *log() { return &m_history; }
    double began() const { return m_agent.log().isEmpty() ? 0 : double(m_agent.log().last().began); }
    QString saying() const { return m_agent.saying(); }
    QVariantMap question() const;
    bool busy() const { return m_agent.busy(); }
    bool listening() const { return m_voice.state() == Voice::Listening; }
    bool hearing() const { return m_voice.state() == Voice::Hearing; }
    bool canListen() const { return m_voice.microphone() && Voice::installed(); }
    QString notice() const { return m_notice; }
    QString missing() const;
    QString provider() const;
    QString server() const { return m_store.text("server"); }
    QString model() const;
    QStringList models() const;
    bool hasKey() const { return !m_store.text("key_" + provider()).isEmpty(); }
    bool startsAtLogin() const;
    bool appsDescribe() const { return m_store.text("appsDescribe") != "no"; }
    QString phoneName() const { return m_phone.paired() ? m_store.text("phoneName") : QString(); }
    bool phoneMayUse() const { return !m_store.text("phoneMayUse").isEmpty(); }
    QString phoneMessage() const { return m_phone.message(); }
    QString pairingCode() const { return m_phone.code(); }
    QVariantList phones() const { return m_phones; }
    bool searching() const { return m_searching; }

    // Whether closing the window should leave it running for the phone.
    Q_INVOKABLE bool staysOn() const { return phoneMayUse() || startsAtLogin(); }

    Q_INVOKABLE bool run(const QString &command);
    // Says more to the command that is going.
    Q_INVOKABLE bool add(const QString &words);
    Q_INVOKABLE void copy(const QString &text);
    Q_INVOKABLE QString linked(const QString &text, const QColor &color) const { return History::linked(text, color.name()); }
    // The window came up, so a command is probably on its way.
    Q_INVOKABLE void expect();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void answer(int id, bool yes);
    Q_INVOKABLE void startFresh() { m_agent.startFresh(); }
    Q_INVOKABLE void toggleListening();
    Q_INVOKABLE void cancelListening() { m_voice.cancel(); }

    // Empty when it was saved, otherwise what is wrong with it.
    Q_INVOKABLE QString connectTo(const QString &provider, const QString &server, const QString &key, const QString &model);
    Q_INVOKABLE void setStartsAtLogin(bool on);
    Q_INVOKABLE void setAppsDescribe(bool on);
    Q_INVOKABLE void findPhones();
    Q_INVOKABLE void pair(const QString &name, const QString &address);
    Q_INVOKABLE void forgetPhone();

    Agent *agent() { return &m_agent; }
    Store *store() { return &m_store; }

    // Set by main.cpp: whether the user is looking at the window.
    void setInFront(std::function<bool()> inFront) { m_inFront = std::move(inFront); }

signals:
    void logChanged();
    void sayingChanged();
    void voiceChanged();
    void noticeChanged();
    void settingsChanged();
    void phoneChanged();
    // The window should come up: it has a question, or an answer to one.
    void wanted();

private:
    void useBrain();
    void usePhone();
    void serve();
    void say(const QString &notice);
    void notify(const QString &title, const QString &text);

    Store m_store;
    Hands *m_hands;
    Brain *m_brain;
    Claude *m_claude = nullptr;
    QNetworkAccessManager m_pages; // apart from the AI connection, so neither ever sees the other's
    Agent m_agent;
    History m_history;
    Phone m_phone;
    Server m_server;
    Voice m_voice;
    bool m_real;
    bool m_searching = false;
    int m_askedId = 0;
    QString m_notice, m_computer;
    QVariantList m_phones;
    QTimer m_serve;
    std::function<bool()> m_inFront;
};
