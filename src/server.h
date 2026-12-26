#pragma once

#include <QHostAddress>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QVector>

#include "agent.h"
#include "store.h"

// Lets the paired phone use this computer, over MCP. Listens only on this
// computer's Tailscale address, and only to the key given to that phone.
class Server : public QObject {
    Q_OBJECT

public:
    Server(Store *store, Agent *agent, QObject *parent = nullptr);

    static constexpr quint16 kPort = 8767;

    // Does nothing while it already listens there.
    bool listen(const QHostAddress &address, quint16 port = kPort);
    void close();
    bool listening() const { return m_server.isListening(); }
    quint16 port() const { return m_server.serverPort(); }

    // How long a request may be held while the command runs.
    int patience = 50000;

private:
    struct Waiting {
        QPointer<QTcpSocket> socket;
        QJsonValue id;
        qint64 until = 0;
    };
    void accept();
    void read(QTcpSocket *socket);
    void answer(QTcpSocket *socket, const QByteArray &method, const QByteArray &path, const QHash<QByteArray, QByteArray> &headers, const QByteArray &body);
    void call(QTcpSocket *socket, const QJsonValue &id, const QString &tool, const QJsonObject &input);
    void hold(QTcpSocket *socket, const QJsonValue &id);
    void flush();
    QJsonObject progress() const;
    static void write(QTcpSocket *socket, int status, const QByteArray &body = {});
    static void result(QTcpSocket *socket, const QJsonValue &id, const QJsonObject &result);
    static void say(QTcpSocket *socket, const QJsonValue &id, const QString &text, bool failed, const QJsonObject &structured = {});

    Store *m_store;
    Agent *m_agent;
    QTcpServer m_server;
    QVector<Waiting> m_waiting;
    QTimer m_tick;
    QString m_last = "Nothing has been run yet.";
    int m_connections = 0;
};
