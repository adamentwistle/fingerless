#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <functional>

#include "agent.h"
#include "store.h"

// The user's phone, running Thumbless, over their Tailscale network.
class Phone : public QObject {
    Q_OBJECT

public:
    Phone(Store *store, Agent *agent, QObject *parent = nullptr);

    bool paired() const { return !m_store->text("phoneKey").isEmpty(); }
    // Lets each device in on the other. The phone asks its owner once, for both.
    void pair(const QString &name, const QString &address, const QString &computer);
    void forget();

    void run(const QString &command, Done done);
    void cancel();

    static constexpr quint16 kPort = 8766;
    quint16 port = kPort;

    QString code() const { return m_code; }
    QString message() const { return m_message; }
    bool pairing() const { return !m_code.isEmpty(); }

signals:
    void changed();

private:
    struct Answer {
        int status = 0; // 0 when it couldn't be reached
        QJsonObject body;
        QString text;
        bool failed = false;
    };
    void post(const QString &address, const QString &key, const QString &method, const QJsonObject &params, std::function<void(const Answer &)> done);
    void tool(const QString &name, const QJsonObject &arguments);
    void hear(const Answer &answer);
    void end(const Outcome &outcome);
    void say(const QString &message);

    Store *m_store;
    Agent *m_agent;
    QNetworkAccessManager m_network;
    Done m_done;
    int m_round = 0;
    QString m_question; // the phone's question that is on this screen too
    QString m_code, m_message;
};
