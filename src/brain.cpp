#include "brain.h"

#include <QJsonDocument>
#include <QNetworkReply>
#include <QSslConfiguration>
#include <QTimer>
#include <memory>

bool Pieces::add(const QByteArray &bytes) {
    const QString before = said();
    m_rest += bytes;
    qsizetype from = 0;
    for (qsizetype end; (end = m_rest.indexOf('\n', from)) >= 0; from = end + 1) {
        const QByteArray line = m_rest.mid(from, end - from).trimmed();
        if (line.startsWith("data:"))
            event(QJsonDocument::fromJson(line.mid(5)).object());
    }
    m_rest.remove(0, from);
    return said() != before;
}

QString Pieces::said() const {
    QStringList words;
    for (const auto &value : m_content)
        if (const QJsonObject block = value.toObject(); block["type"] == "text")
            words << block["text"].toString();
    return words.join('\n').trimmed();
}

void Pieces::event(const QJsonObject &event) {
    const QString type = event["type"].toString();
    if (type == "message_start") {
        m_usage = event["message"].toObject()["usage"].toObject();
    } else if (type == "content_block_start") {
        m_content << event["content_block"];
        m_input.clear();
    } else if (type == "content_block_delta" && !m_content.isEmpty()) {
        QJsonObject block = m_content.last().toObject();
        const QJsonObject delta = event["delta"].toObject();
        if (delta["type"] == "input_json_delta") {
            m_input += delta["partial_json"].toString().toUtf8();
            return;
        }
        for (const QString field : {"text", "thinking", "signature"})
            if (delta.contains(field))
                block[field] = block[field].toString() + delta[field].toString();
        m_content.replace(m_content.size() - 1, block);
    } else if (type == "content_block_stop" && !m_input.isEmpty()) {
        QJsonObject block = m_content.last().toObject();
        block["input"] = QJsonDocument::fromJson(m_input).object();
        m_content.replace(m_content.size() - 1, block);
        m_input.clear();
    } else if (type == "message_delta") {
        m_stop = event["delta"].toObject()["stop_reason"].toString();
        const QJsonObject usage = event["usage"].toObject();
        for (auto it = usage.begin(); it != usage.end(); ++it)
            m_usage[it.key()] = it.value();
    } else if (type == "message_stop") {
        m_complete = true;
    } else if (type == "error") {
        m_problem = event["error"].toObject()["message"].toString().left(300);
        if (m_problem.isEmpty())
            m_problem = "unknown";
    }
}

void Claude::use(const QString &who, const QString &address, const QString &key, const QString &model) {
    m_who = who;
    m_address = address;
    m_key = key;
    m_model = model;
}

void Claude::cancel() {
    ++m_round;
    if (m_running)
        m_running->abort();
}

// Connects without sending anything, so the first step doesn't wait for that.
void Claude::getReady() {
    const QUrl url(m_address);
    if (m_running || url.host().isEmpty())
        return;
    if (url.scheme() != "https")
        return m_network.connectToHost(url.host(), quint16(url.port(80)));
    // It is only used again by a request that would have made the same offer.
    QSslConfiguration offer = QSslConfiguration::defaultConfiguration();
    offer.setAllowedNextProtocols({QSslConfiguration::ALPNProtocolHTTP2, QSslConfiguration::NextProtocolHttp1_1});
    m_network.connectToHostEncrypted(url.host(), quint16(url.port(443)), offer);
}

void Claude::next(const QString &system, const QJsonArray &tools, const QJsonArray &messages,
                  std::function<void(const Reply &)> done) {
    const QJsonObject body{
        {"model", m_model},
        {"max_tokens", 8000},
        {"stream", true},
        // Marked by itself as well, because every command shares it and the tools before it, but not what follows.
        {"system", QJsonArray{QJsonObject{{"type", "text"}, {"text", system}, {"cache_control", QJsonObject{{"type", "ephemeral"}}}}}},
        {"tools", tools},
        {"messages", messages},
        {"cache_control", QJsonObject{{"type", "ephemeral"}}},
        {"output_config", QJsonObject{{"effort", "low"}}},
    };
    ++m_round;
    send(QJsonDocument(body).toJson(QJsonDocument::Compact), 0, std::move(done));
}

void Claude::send(const QByteArray &body, int attempt, std::function<void(const Reply &)> done) {
    QNetworkRequest request(QUrl(m_address + "/v1/messages"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("anthropic-version", "2023-06-01");
    request.setRawHeader("x-api-key", m_key.toUtf8());
    request.setRawHeader("Authorization", "Bearer " + m_key.toUtf8());
    // A redirect would hand the key to someone else.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(90000);
    auto *reply = m_network.post(request, body);
    m_running = reply;
    const int round = m_round;
    const auto pieces = std::make_shared<Pieces>();
    const auto streamed = [reply] { return reply->header(QNetworkRequest::ContentTypeHeader).toString().contains("event-stream"); };
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, round, pieces, streamed] {
        if (round == m_round && streamed() && pieces->add(reply->readAll()))
            emit saying(pieces->said());
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, round, body, attempt, done, pieces, streamed] {
        reply->deleteLater();
        if (round != m_round)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 200 && streamed()) {
            pieces->add(reply->readAll() + '\n');
            if (pieces->complete())
                return done(pieces->reply());
            emit saying({});
            if (attempt < 2) {
                QTimer::singleShot(1500 * (attempt + 1), this, [this, round, body, attempt, done] {
                    if (round == m_round)
                        send(body, attempt + 1, done);
                });
            } else if (pieces->problem().isEmpty()) {
                done({{}, {}, tr("I couldn't reach %1. Check the connection.").arg(m_who), {}});
            } else {
                done({{}, {}, tr("%1 returned an error (%2): %3").arg(m_who).arg(status).arg(pieces->problem()), {}});
            }
            return;
        }
        const QJsonObject answer = QJsonDocument::fromJson(reply->readAll()).object();
        const QString why = answer["error"].toObject()["message"].toString().left(300);
        if (status == 200 && answer["content"].isArray()) {
            done({answer["content"].toArray(), answer["stop_reason"].toString(), {}, answer["usage"].toObject()});
        } else if ((status == 429 || status >= 500) && attempt < 2) {
            QTimer::singleShot(1500 * (attempt + 1), this, [this, round, body, attempt, done] {
                if (round == m_round)
                    send(body, attempt + 1, done);
            });
        } else if (status == 0) {
            done({{}, {}, tr("I couldn't reach %1. Check the connection.").arg(m_who), {}});
        } else if (status == 401 || status == 403) {
            done({{}, {}, tr("%1 rejected the API key. Check it in Settings.").arg(m_who), {}});
        } else if (status == 402) {
            done({{}, {}, tr("Your %1 account is out of credit.").arg(m_who), {}});
        } else if (status == 429) {
            done({{}, {}, tr("%1 is limiting this key. Try again in a minute.").arg(m_who), {}});
        } else {
            done({{}, {}, tr("%1 returned an error (%2): %3").arg(m_who).arg(status).arg(why), {}});
        }
    });
}
