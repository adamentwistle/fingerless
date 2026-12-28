#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <functional>

struct Reply {
    QJsonArray content; // handed back untouched, so its reasoning carries on
    QString stop;
    QString problem; // ready to show; empty when the reply is good
    QJsonObject usage;
};

// The model that decides what to do next. Tests use a fake.
class Brain : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;
    virtual void next(const QString &system, const QJsonArray &tools, const QJsonArray &messages,
                      std::function<void(const Reply &)> done) = 0;
    virtual void cancel() = 0;
    // A command is probably on its way.
    virtual void getReady() {}

signals:
    // What the model has said so far in this turn, while it is still talking.
    void saying(const QString &text);
};

// Puts a reply together from the pieces it is streamed in.
class Pieces {
public:
    // True when that added to what is being said.
    bool add(const QByteArray &bytes);
    QString said() const;
    Reply reply() const { return {m_content, m_stop, {}, m_usage}; }
    bool complete() const { return m_complete; }
    QString problem() const { return m_problem; }

private:
    void event(const QJsonObject &event);

    QByteArray m_rest; // a line that hasn't ended yet
    QJsonArray m_content;
    QByteArray m_input; // the JSON of the call being written
    QString m_stop, m_problem;
    QJsonObject m_usage;
    bool m_complete = false;
};

// Anthropic's format, which OpenRouter and the user's own proxy speak too.
class Claude : public Brain {
    Q_OBJECT

public:
    using Brain::Brain;
    void use(const QString &who, const QString &address, const QString &key, const QString &model);
    void next(const QString &system, const QJsonArray &tools, const QJsonArray &messages,
              std::function<void(const Reply &)> done) override;
    void cancel() override;
    void getReady() override;

private:
    void send(const QByteArray &body, int attempt, std::function<void(const Reply &)> done);

    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_running;
    QString m_who, m_address, m_key, m_model;
    int m_round = 0;
};
