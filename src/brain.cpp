#include "brain.h"

#include <QJsonDocument>
#include <QNetworkReply>
#include <QTimer>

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

void Claude::next(const QString &system, const QJsonArray &tools, const QJsonArray &messages,
                  std::function<void(const Reply &)> done) {
    const QJsonObject body{
        {"model", m_model},
        {"max_tokens", 8000},
        {"system", system},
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
    connect(reply, &QNetworkReply::finished, this, [this, reply, round, body, attempt, done] {
        reply->deleteLater();
        if (round != m_round)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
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
