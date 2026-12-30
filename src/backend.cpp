#include "backend.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QLocale>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include "direct.h"
#include "page.h"
#include "tailnet.h"

namespace {

QString autostartFile() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/autostart/fingerless.desktop";
}

} // namespace

Backend::Backend(Hands *hands, Brain *brain, const QString &settings, QObject *parent)
    : QObject(parent), m_store(settings), m_hands(hands ? hands : new Hypruse(this)), m_brain(brain), m_agent(m_hands, m_brain ? m_brain : (m_brain = m_claude = new Claude(this))),
      m_phone(&m_store, &m_agent), m_server(&m_store, &m_agent), m_real(!hands) {
    connect(&m_agent, &Agent::changed, this, [this] {
        emit logChanged();
        const auto &question = m_agent.question();
        if (question && question->id != m_askedId) {
            m_askedId = question->id;
            // Asked from the phone, it is answered on the phone.
            if (!m_agent.log().last().fromPhone)
                emit wanted();
        }
    });
    connect(&m_agent, &Agent::sayingChanged, this, &Backend::sayingChanged);
    connect(&m_agent, &Agent::finished, this, [this](const QString &answer, bool fromPhone) {
        m_phone.cancel();
        if (!fromPhone && !(m_inFront && m_inFront()))
            notify(tr("Fingerless"), answer);
    });
    connect(&m_phone, &Phone::changed, this, [this] {
        usePhone();
        serve();
        emit phoneChanged();
    });
    connect(&m_voice, &Voice::changed, this, &Backend::voiceChanged);
    connect(&m_voice, &Voice::failed, this, &Backend::say);
    connect(&m_voice, &Voice::heard, this, [this](const QString &text) {
        if (!run(text))
            say(tr("I heard “%1”, but I'm still busy.").arg(text));
    });
    // Tailscale may come up after us or change address, and announces neither to other programs.
    m_serve.setInterval(30000);
    connect(&m_serve, &QTimer::timeout, this, &Backend::serve);
    m_agent.appsDescribe = appsDescribe();
    if (m_real)
        m_agent.page = [this](const QUrl &url, Done done) { Page::read(this, &m_pages, url, std::move(done)); };
    if (m_real)
        m_agent.warm = [this](const QString &command) {
            for (const QString &host : Page::named(command, QLocale::system().name().section('_', 0, 0)))
                Page::warm(this, &m_pages, host);
        };
    if (m_real)
        m_agent.direct = [this](const QString &what, const QString &value, Done done) { Direct::control(this, what, value, std::move(done)); };
    if (auto *hypruse = qobject_cast<Hypruse *>(m_hands))
        hypruse->setAppsDescribe(appsDescribe());
    useBrain();
    usePhone();
    serve();
}

// ---- What is going on ----

QVariantList Backend::log() const {
    QVariantList all;
    for (const auto &exchange : m_agent.log())
        all << QVariantMap{{"command", exchange.command}, {"added", exchange.added}, {"answer", exchange.answer}, {"fromPhone", exchange.fromPhone},
                           {"step", exchange.steps.isEmpty() ? tr("Starting") : exchange.steps.last()}, {"steps", exchange.steps}, {"began", exchange.began},
                           {"seconds", exchange.seconds}};
    return all;
}

QVariantMap Backend::question() const {
    const auto &question = m_agent.question();
    if (!question)
        return {};
    return {{"id", question->id}, {"title", question->title}, {"detail", question->detail}, {"yes", question->yes},
            {"where", question->where}, {"why", question->why}, {"words", question->words}};
}

void Backend::say(const QString &notice) {
    m_notice = notice;
    emit noticeChanged();
}

void Backend::notify(const QString &title, const QString &text) {
    // Notification daemons read markup, and the text can quote anyone.
    if (m_real)
        QProcess::startDetached("notify-send", {"--app-name=Fingerless", "--icon=fingerless", "--", title, text.toHtmlEscaped()});
}

QString Backend::missing() const {
    if (m_real && !Hypruse::installed())
        return tr("hypruse isn't installed. It is what presses and types for Fingerless.");
    if (!hasKey())
        return tr("Add an AI connection to get started.");
    return {};
}

bool Backend::run(const QString &command) {
    say({});
    if (const QString problem = missing(); !problem.isEmpty()) {
        say(problem);
        return false;
    }
    if (!m_agent.busy())
        return m_agent.start(command);
    say(tr("I'm still busy with the last command, so I didn't start “%1”.").arg(command));
    return false;
}

bool Backend::add(const QString &words) {
    say({});
    if (m_agent.add(words))
        return true;
    if (m_agent.busy())
        say(tr("Your phone started this one, so change it there, or stop it."));
    return false;
}

void Backend::copy(const QString &text) { QGuiApplication::clipboard()->setText(text); }

void Backend::expect() {
    if (m_real)
        m_voice.lookForMicrophone();
    if (missing().isEmpty())
        m_hands->getReady();
    connectAhead();
}

void Backend::connectAhead() {
    if (missing().isEmpty())
        m_brain->getReady();
}

void Backend::stop() { m_agent.stop(); }

void Backend::answer(int id, bool yes) { m_agent.answer(id, yes); }

void Backend::toggleListening() {
    say({});
    if (m_voice.state() == Voice::Listening)
        m_voice.stop();
    else if (!m_agent.busy()) {
        connectAhead();
        m_voice.start();
    }
}

// ---- The AI connection ----

QString Backend::provider() const {
    const QString chosen = m_store.text("provider");
    return chosen.isEmpty() ? QString("anthropic") : chosen;
}

QStringList Backend::models() const {
    if (provider() == "openrouter")
        return {"anthropic/claude-sonnet-5.6", "anthropic/claude-opus-5.6", "openai/gpt-6.2-sol", "google/gemini-4-neon"};
    return {"claude-sonnet-5-6", "claude-opus-5-6", "claude-haiku-5-5"};
}

QString Backend::model() const {
    const QString chosen = m_store.text("model_" + provider());
    return chosen.isEmpty() ? models().first() : chosen;
}

QString Backend::connectTo(const QString &provider, const QString &server, const QString &key, const QString &model) {
    QString address = server.trimmed();
    while (address.endsWith('/'))
        address.chop(1);
    if (address.endsWith("/v1"))
        address.chop(3);
    if (provider == "own") {
        const QUrl url(address, QUrl::StrictMode);
        const QHostAddress host(url.host());
        const bool near = url.host() == "localhost" || host.isLoopback() || Tailnet::contains(host) || url.host().endsWith(".ts.net");
        if (!url.isValid() || url.host().isEmpty() || (url.scheme() != "https" && url.scheme() != "http"))
            return tr("The address should look like http://127.0.0.1:8317.");
        if (url.scheme() == "http" && !near)
            return tr("Use https for that address, or your key could be read on the way.");
    }
    // A key for one server is never sent to another.
    const bool moved = provider == "own" && address != m_store.text("server");
    if (key.trimmed().isEmpty() && (moved || m_store.text("key_" + provider).isEmpty()))
        return tr("Enter the API key.");
    QJsonObject values{{"provider", provider}, {"model_" + provider, model.trimmed()}};
    if (provider == "own")
        values["server"] = address;
    if (!key.trimmed().isEmpty())
        values["key_" + provider] = key.trimmed();
    m_store.set(values);
    useBrain();
    m_agent.moveOn();
    emit settingsChanged();
    return m_store.problem();
}

void Backend::useBrain() {
    if (!m_claude)
        return;
    const QString chosen = provider(), key = m_store.text("key_" + chosen);
    if (chosen == "openrouter")
        m_claude->use("OpenRouter", "https://openrouter.ai/api", key, model());
    else if (chosen == "own")
        m_claude->use(tr("Your server"), server(), key, model());
    else
        m_claude->use("Anthropic", "https://api.anthropic.com", key, model());
}

// ---- The phone ----

void Backend::usePhone() {
    if (m_phone.paired())
        m_agent.phone = [this](const QString &command, Done done) { m_phone.run(command, std::move(done)); };
    else
        m_agent.phone = nullptr;
}

void Backend::serve() {
    if (!m_real)
        return;
    if (!phoneMayUse()) {
        m_serve.stop();
        m_server.close();
        return;
    }
    m_serve.start();
    Tailnet::ask(this, [this](const Tailnet::Status &status) {
        if (status.address.isEmpty() || !phoneMayUse())
            m_server.close();
        else
            m_server.listen(QHostAddress(status.address));
    });
}

void Backend::findPhones() {
    if (m_searching || !m_real)
        return;
    m_searching = true;
    emit phoneChanged();
    Tailnet::ask(this, [this](const Tailnet::Status &status) {
        m_searching = false;
        m_computer = status.name;
        m_phones.clear();
        for (const auto &phone : status.phones)
            m_phones << QVariantMap{{"name", phone.name}, {"address", phone.address}, {"online", phone.online}};
        emit phoneChanged();
    });
}

void Backend::pair(const QString &name, const QString &address) { m_phone.pair(name, address, m_computer); }

void Backend::forgetPhone() { m_phone.forget(); }

// ---- Starting at login ----

void Backend::setAppsDescribe(bool on) {
    m_store.set("appsDescribe", on ? "yes" : "no");
    m_agent.appsDescribe = on;
    if (auto *hypruse = qobject_cast<Hypruse *>(m_hands)) {
        hypruse->setAppsDescribe(on);
        hypruse->askAppsToDescribe(on);
    }
    emit settingsChanged();
}

bool Backend::startsAtLogin() const { return m_real && QFile::exists(autostartFile()); }

void Backend::setStartsAtLogin(bool on) {
    if (!m_real)
        return;
    const QString path = autostartFile();
    if (!on) {
        QFile::remove(path);
    } else {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile file(path);
        file.setDirectWriteFallback(false);
        const QByteArray entry = "[Desktop Entry]\nType=Application\nName=Fingerless\nExec=\"" + QCoreApplication::applicationFilePath().toUtf8() + "\" --background\nIcon=fingerless\n";
        if (!file.open(QIODevice::WriteOnly) || file.write(entry) != entry.size() || !file.commit())
            say(tr("That couldn't be saved: %1").arg(file.errorString()));
    }
    emit settingsChanged();
}
