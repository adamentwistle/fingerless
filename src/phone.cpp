#include "phone.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTimer>

#include "server.h"

Phone::Phone(Store *store, Agent *agent, QObject *parent) : QObject(parent), m_store(store), m_agent(agent) {
    m_network.setProxy(QNetworkProxy::NoProxy);
}

void Phone::post(const QString &address, const QString &key, const QString &method, const QJsonObject &params, std::function<void(const Answer &)> done) {
    QNetworkRequest request(QUrl(QString("http://%1:%2/mcp").arg(address).arg(port)));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Authorization", "Bearer " + key.toUtf8());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(70000); // The phone answers within 50 s.
    auto *reply = m_network.post(request, QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", 1}, {"method", method}, {"params", params}}).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        Answer answer;
        answer.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        answer.body = QJsonDocument::fromJson(reply->readAll()).object();
        const QJsonObject result = answer.body["result"].toObject();
        answer.failed = answer.status != 200 || answer.body.contains("error") || result["isError"].toBool();
        for (const auto &part : result["content"].toArray())
            answer.text += part.toObject()["text"].toString();
        done(answer);
    });
}

// ---- Pairing ----

void Phone::say(const QString &message) {
    m_message = message;
    m_code.clear();
    emit changed();
}

void Phone::pair(const QString &name, const QString &address, const QString &computer) {
    if (pairing())
        return;
    const QString key = Store::randomKey();
    m_code = Store::code(key);
    m_message.clear();
    emit changed();
    const QJsonObject hello{{"protocolVersion", "2025-06-18"}, {"capabilities", QJsonObject()}, {"clientInfo", QJsonObject{{"name", "fingerless"}, {"version", "1"}}}};
    post(address, key, "initialize", hello, [=, this](const Answer &answer) {
        if (answer.status == 0)
            return say(tr("%1 didn't answer. On the phone, open Thumbless and turn on Settings > Use from my computer.").arg(name));
        if (answer.status == 401)
            return say(tr("%1 didn't let this computer in. Unlock it, wait 20 seconds, and try again.").arg(name));
        if (answer.failed)
            return say(tr("%1 gave an answer I didn't understand. Is Thumbless up to date?").arg(name));
        // Now the other way round, so the phone can use this computer.
        const QString back = Store::randomKey();
        post(address, key, "fingerless/pair", {{"name", computer}, {"port", Server::kPort}, {"key", back}}, [=, this](const Answer &second) {
            m_store->set({{"phoneName", name}, {"phoneAddress", address}, {"phoneKey", key}, {"phoneMayUse", second.failed ? QString() : Store::hash(back)}});
            say(second.failed ? tr("Paired, but this phone can't use the computer yet. Update Thumbless to 0.12, then pair again.") : tr("Paired. Each can now use the other."));
        });
    });
}

void Phone::forget() {
    cancel();
    m_store->set({{"phoneName", ""}, {"phoneAddress", ""}, {"phoneKey", ""}, {"phoneMayUse", ""}});
    say(tr("Forgotten here. To stop this computer using the phone, also choose Forget computers in Thumbless."));
}

// ---- Commands ----

void Phone::run(const QString &command, Done done) {
    ++m_round;
    m_done = std::move(done);
    m_question.clear();
    tool("run_command", {{"command", command}});
}

void Phone::cancel() {
    if (!m_done)
        return;
    ++m_round;
    m_done = nullptr;
    m_question.clear();
    post(m_store->text("phoneAddress"), m_store->text("phoneKey"), "tools/call", {{"name", "stop_command"}, {"arguments", QJsonObject()}}, [](const Answer &) {});
}

void Phone::tool(const QString &name, const QJsonObject &arguments) {
    post(m_store->text("phoneAddress"), m_store->text("phoneKey"), "tools/call", {{"name", name}, {"arguments", arguments}},
         [this, round = m_round](const Answer &answer) {
             if (round == m_round)
                 hear(answer);
         });
}

void Phone::end(const Outcome &outcome) {
    ++m_round;
    if (!m_question.isEmpty())
        m_agent->withdraw();
    m_question.clear();
    if (const Done done = std::exchange(m_done, nullptr))
        done(outcome);
}

void Phone::hear(const Answer &answer) {
    static const QString finished = "Finished. The phone says: ", waiting = "Waiting for the user to answer: ";
    if (answer.status == 0)
        return end({tr("The phone can't be reached. It may be off, or not connected to Tailscale."), {}, {}, true});
    if (answer.status == 401)
        return end({tr("The phone no longer lets this computer in. Pair it again in Settings."), {}, {}, true});
    if (answer.failed)
        return end({answer.text.isEmpty() ? tr("The phone returned an error.") : answer.text, {}, {}, true});
    if (answer.text.startsWith(finished))
        return end({"The phone says:\n<screen>\n" + answer.text.mid(finished.size()) + "\n</screen>", {}, {}, false});

    const auto again = [this](int delay) {
        QTimer::singleShot(delay, this, [this, round = m_round] {
            if (round == m_round)
                tool("command_status", {});
        });
    };
    if (!answer.text.startsWith(waiting)) {
        if (!m_question.isEmpty()) // It was answered on the phone.
            m_agent->withdraw();
        m_question.clear();
        return again(0);
    }
    if (answer.text == m_question)
        return again(2000);
    if (!m_question.isEmpty())
        m_agent->withdraw();
    m_question = answer.text;
    const QString question = answer.text.mid(waiting.size()).section('\n', 0, -2);
    // Only the last line is the phone's own; the question can quote anyone.
    static const QRegularExpression number("question_id (\\d+)");
    const auto match = number.match(answer.text.section('\n', -1));
    if (!match.hasMatch()) {
        m_agent->show(tr("Waiting for your answer on the phone"));
        return again(2000);
    }
    const int id = match.captured(1).toInt();
    Agent::Question asked{0, tr("Your phone asks"), question, tr("Allow"), {}, {}, {}};
    // What it asks, then the exact words it would send.
    asked.where = question.section("\n\n", 0, 0);
    asked.words = question.section("\n\n", 1).trimmed();
    if (asked.words.startsWith(QChar(0x201c)) && asked.words.endsWith(QChar(0x201d)))
        asked.words = asked.words.mid(1, asked.words.size() - 2);
    m_agent->ask(asked, [this, id](bool yes) {
        ++m_round; // Drops the poll that is under way.
        m_question.clear();
        tool("answer_question", {{"question_id", id}, {"yes", yes}});
    });
    again(2000);
}
