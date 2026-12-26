#include "server.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>

#include "tailnet.h"

namespace {

constexpr int kMostBody = 256 * 1024;
constexpr int kMostHeaders = 16 * 1024;

// Takes as long for a wrong key as for a right one.
bool same(const QString &a, const QString &b) {
    if (a.isEmpty() || a.size() != b.size())
        return false;
    int different = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
        different |= a[i].unicode() ^ b[i].unicode();
    return different == 0;
}

QJsonObject tool(const QString &name, const QString &description, const QJsonObject &properties, const QJsonArray &required, bool readOnly) {
    return {{"name", name},
            {"description", description},
            {"inputSchema", QJsonObject{{"type", "object"}, {"properties", properties}, {"required", required}}},
            {"annotations", QJsonObject{{"readOnlyHint", readOnly}, {"destructiveHint", !readOnly}}}};
}

} // namespace

Server::Server(Store *store, Agent *agent, QObject *parent) : QObject(parent), m_store(store), m_agent(agent) {
    connect(&m_server, &QTcpServer::newConnection, this, &Server::accept);
    connect(m_agent, &Agent::finished, this, [this](const QString &answer, bool fromPhone) {
        if (fromPhone)
            m_last = answer;
    });
    connect(m_agent, &Agent::changed, this, &Server::flush, Qt::QueuedConnection);
    m_tick.setInterval(500);
    connect(&m_tick, &QTimer::timeout, this, &Server::flush);
}

bool Server::listen(const QHostAddress &address, quint16 port) {
    if (m_server.isListening() && m_server.serverAddress() == address)
        return true;
    m_server.close();
    return m_server.listen(address, port);
}

void Server::close() { m_server.close(); }

void Server::accept() {
    while (QTcpSocket *socket = m_server.nextPendingConnection()) {
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QObject::destroyed, this, [this] { --m_connections; });
        if (++m_connections > 12 || !(Tailnet::contains(socket->peerAddress()) || socket->peerAddress().isLoopback())) {
            socket->abort();
            continue;
        }
        socket->setReadBufferSize(kMostBody + kMostHeaders);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { read(socket); });
        QTimer::singleShot(15000, socket, [socket] {
            if (!socket->property("asked").toBool())
                socket->abort();
        });
    }
}

void Server::read(QTcpSocket *socket) {
    if (socket->property("asked").toBool()) {
        socket->readAll();
        return;
    }
    const QByteArray all = socket->peek(kMostBody + kMostHeaders);
    const qsizetype end = all.indexOf("\r\n\r\n");
    if (end < 0) {
        if (all.size() > kMostHeaders)
            socket->abort();
        return;
    }
    QList<QByteArray> lines = all.left(end).split('\n');
    const QList<QByteArray> start = lines.takeFirst().trimmed().split(' ');
    QHash<QByteArray, QByteArray> headers;
    for (const QByteArray &line : lines) {
        const qsizetype colon = line.indexOf(':');
        headers.insert(line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed());
    }
    bool number = true;
    const int length = headers.contains("content-length") ? headers["content-length"].toInt(&number) : 0;
    if (start.size() != 3 || !number || length < 0 || length > kMostBody || end > kMostHeaders)
        return socket->abort();
    if (all.size() < end + 4 + length)
        return;
    socket->setProperty("asked", true);
    answer(socket, start[0], start[1].split('?').first(), headers, all.mid(end + 4, length));
}

void Server::answer(QTcpSocket *socket, const QByteArray &method, const QByteArray &path, const QHash<QByteArray, QByteArray> &headers, const QByteArray &body) {
    if (path != "/mcp")
        return write(socket, 404);
    // Web pages send Origin; the phone doesn't. This keeps websites out.
    if (headers.contains("origin"))
        return write(socket, 403);
    QByteArray key = headers.value("authorization");
    if (!key.startsWith("Bearer ") || !same(Store::hash(QString::fromUtf8(key.mid(7).trimmed())), m_store->text("phoneMayUse")))
        return write(socket, 401);
    if (method != "POST")
        return write(socket, 405);
    const QJsonObject message = QJsonDocument::fromJson(body).object();
    const QJsonValue id = message["id"];
    if (id.isUndefined())
        return write(socket, message.isEmpty() ? 400 : 202);
    const QString what = message["method"].toString();
    const QJsonObject params = message["params"].toObject();
    if (what == "initialize")
        return result(socket, id,
                      {{"protocolVersion", "2025-06-18"},
                       {"capabilities", QJsonObject{{"tools", QJsonObject()}}},
                       {"serverInfo", QJsonObject{{"name", "fingerless"}, {"version", QCoreApplication::applicationVersion()}}}});
    if (what == "ping")
        return result(socket, id, {});
    if (what == "tools/list")
        return result(socket, id, {{"tools", QJsonArray{
            tool("run_command", "Have the computer do something in any app, described in plain words. It must be unlocked.",
                 {{"command", QJsonObject{{"type", "string"}}}, {"fresh", QJsonObject{{"type", "boolean"}}}}, {"command"}, false),
            tool("command_status", "Wait up to 50 seconds for the running command and say how it is going.", {}, {}, true),
            tool("answer_question", "Pass on the user's own answer to the question the computer asked.",
                 {{"question_id", QJsonObject{{"type", "integer"}}}, {"yes", QJsonObject{{"type", "boolean"}}}}, {"question_id", "yes"}, false),
            tool("stop_command", "Stop the running command.", {}, {}, false),
        }}});
    if (what == "tools/call")
        return call(socket, id, params["name"].toString(), params["arguments"].toObject());
    write(socket, 200, QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"error", QJsonObject{{"code", -32601}, {"message", "Unknown method"}}}}).toJson(QJsonDocument::Compact));
}

void Server::call(QTcpSocket *socket, const QJsonValue &id, const QString &tool, const QJsonObject &input) {
    const bool phones = m_agent->busy() && m_agent->log().last().fromPhone;
    if (tool == "run_command") {
        if (m_agent->busy())
            return say(socket, id, "The computer is already busy with a command.", true);
        if (input["fresh"].toBool())
            m_agent->startFresh();
        if (!m_agent->start(input["command"].toString().left(4000), true))
            return say(socket, id, "The command is empty.", true);
        return hold(socket, id);
    }
    if (tool == "command_status")
        return hold(socket, id);
    // The phone may only answer and stop what it started itself.
    if (tool == "answer_question") {
        if (!phones || !m_agent->answer(input["question_id"].toInt(), input["yes"].toBool()))
            return say(socket, id, "That question is no longer waiting. Call command_status.", true);
        return hold(socket, id);
    }
    if (tool == "stop_command") {
        if (phones)
            m_agent->stop();
        return say(socket, id, "Stopped.", false);
    }
    say(socket, id, "Unknown tool: " + tool, true);
}

// ---- Waiting for the command ----

void Server::hold(QTcpSocket *socket, const QJsonValue &id) {
    m_waiting << Waiting{socket, id, QDateTime::currentMSecsSinceEpoch() + patience};
    m_tick.start();
    flush();
}

QJsonObject Server::progress() const {
    const bool phones = m_agent->busy() && m_agent->log().last().fromPhone;
    if (!phones)
        return {{"state", "finished"}, {"answer", m_last}};
    if (const auto &question = m_agent->question())
        return {{"state", "question"}, {"question_id", question->id}, {"title", question->title}, {"detail", question->detail}, {"yes", question->yes}};
    const QStringList steps = m_agent->log().last().steps;
    return {{"state", "working"}, {"step", steps.isEmpty() ? QString() : steps.last()}};
}

void Server::flush() {
    if (m_waiting.isEmpty())
        return m_tick.stop();
    const QJsonObject now = progress();
    const QString state = now["state"].toString();
    const qint64 time = QDateTime::currentMSecsSinceEpoch();
    QVector<Waiting> still;
    for (const Waiting &one : std::exchange(m_waiting, {})) {
        if (!one.socket)
            continue;
        if (state == "working" && time < one.until) {
            still << one;
            continue;
        }
        const QString words = state == "finished"   ? "Finished. The computer says: " + now["answer"].toString()
                              : state == "question" ? "Waiting for the user to answer: " + now["title"].toString() + "\n\n" + now["detail"].toString()
                                                    : QString("Still working. Call command_status to keep waiting.");
        say(one.socket, one.id, words, false, now);
    }
    m_waiting += still;
}

void Server::write(QTcpSocket *socket, int status, const QByteArray &body) {
    static const QHash<int, QByteArray> reasons{{200, "OK"}, {202, "Accepted"}, {400, "Bad Request"}, {401, "Unauthorized"}, {403, "Forbidden"}, {404, "Not Found"}, {405, "Method Not Allowed"}};
    socket->write("HTTP/1.1 " + QByteArray::number(status) + ' ' + reasons.value(status) + "\r\nContent-Type: application/json\r\nContent-Length: "
                  + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
    socket->disconnectFromHost();
}

void Server::result(QTcpSocket *socket, const QJsonValue &id, const QJsonObject &result) {
    write(socket, 200, QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"result", result}}).toJson(QJsonDocument::Compact));
}

void Server::say(QTcpSocket *socket, const QJsonValue &id, const QString &text, bool failed, const QJsonObject &structured) {
    QJsonObject answer{{"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", text}}}}, {"isError", failed}};
    if (!structured.isEmpty())
        answer["structuredContent"] = structured;
    result(socket, id, answer);
}
