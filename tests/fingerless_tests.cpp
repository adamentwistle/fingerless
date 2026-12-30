#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTextDocument>
#include <QtTest>

#include "apps.h"
#include "backend.h"
#include "direct.h"
#include "dock.h"
#include "instant.h"
#include "page.h"
#include "safety.h"
#include "tailnet.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

// A desktop with a chat, a browser, a terminal and our own window. It answers
// at once and keeps what it was asked to do.
class FakeHands : public Hands {
public:
    QList<QPair<QString, QJsonObject>> done;
    QStringList read; // windows it listed or took a picture of, which changes nothing
    QStringList order;
    QJsonArray controls;
    bool isLocked = false;
    QString active, hidden;
    QString launched; // what an app that was started says about its window
    QString sent; // what pressing Send puts in the chat
    QList<QImage> pictures; // the last one stays

    void call(const QString &tool, const QJsonObject &arguments, Done reply) override {
        if (tool == "desktop") {
            QJsonArray windows;
            for (const char *name : {"slack", "brave-browser", "Alacritty", "fingerless"})
                windows << QJsonObject{{"address", QString("0x") + name}, {"class", name}, {"title", QString("Title of ") + name},
                                       {"workspace", 1}, {"at", QJsonArray{0, 0}}, {"size", QJsonArray{800, 600}}, {"visible", hidden != QString("0x") + name}};
            return reply({QJsonDocument(QJsonObject{{"windows", windows}, {"active_window", active}}).toJson(), {}, {}, false});
        }
        if (tool == "ui" || tool == "screenshot")
            read << arguments["window"].toString();
        if (tool == "ui")
            return reply({QJsonDocument(controls).toJson(), {}, {}, false});
        if (tool != "screenshot")
            done << qMakePair(tool, arguments);
        if (tool == "click_ui" && arguments["name"] == "Send" && !sent.isEmpty())
            controls = {QJsonObject{{"role", "entry"}, {"name", "Message"}, {"x", 10}, {"y", 10}}, QJsonObject{{"role", "static"}, {"name", sent}, {"x", 10}, {"y", 5}}};
        if (tool == "screenshot" && !pictures.isEmpty()) {
            QByteArray png;
            QBuffer buffer(&png);
            (pictures.size() > 1 ? pictures.takeFirst() : pictures.first()).save(&buffer, "PNG");
            return reply({R"({"geometry":[0,0,800,600],"scale":0.5})", png.toBase64(), "image/png", false});
        }
        if (tool == "screenshot")
            return reply({R"({"geometry":[0,0,800,600],"scale":0.5})", "abc", "image/jpeg", false});
        reply({tool == "launch" && !launched.isEmpty() ? launched : "ok", {}, {}, false});
    }
    void locked(std::function<void(bool)> reply) override { reply(isLocked); }
    void recent(std::function<void(const QStringList &)> reply) override { reply(order); }
    QStringList tools() const {
        QStringList names;
        for (const auto &one : done)
            names << one.first;
        return names;
    }
};

// Takes the steps it is given, then says "All done."
class FakeBrain : public Brain {
public:
    QList<QPair<QString, QJsonObject>> steps;
    QJsonArray seen;
    QStringList offered;
    bool hang = false;
    bool together = false; // all steps in one turn
    std::function<void()> meanwhile; // happens once, while it is thinking
    int turns = 0;

    void next(const QString &, const QJsonArray &tools, const QJsonArray &messages, std::function<void(const Reply &)> reply) override {
        seen = messages;
        ++turns;
        offered.clear();
        for (const auto &tool : tools)
            offered << tool.toObject()["name"].toString();
        if (hang)
            return;
        if (const auto now = std::exchange(meanwhile, nullptr))
            now();
        if (steps.isEmpty())
            return reply({QJsonArray{QJsonObject{{"type", "text"}, {"text", "All done."}}}, "end_turn", {}, {}});
        QJsonArray calls;
        do {
            const auto step = steps.takeFirst();
            calls << QJsonObject{{"type", "tool_use"}, {"id", "t"}, {"name", step.first}, {"input", step.second}};
        } while (together && !steps.isEmpty());
        reply({calls, "tool_use", {}, {}});
    }
    void cancel() override {}
    // What the last step was told.
    QString told() const {
        const QJsonObject result = seen.last().toObject()["content"].toArray().last().toObject();
        return result["content"].toArray().last().toObject()["text"].toString();
    }
};

struct Desk {
    FakeHands hands;
    FakeBrain brain;
    Agent agent{&hands, &brain};
    Desk() { agent.settle = 0; }
    QString answer() const { return agent.log().last().answer; }
};

QJsonObject control(const QString &role, const QString &name, int x = 10, int y = 10, const QString &value = {}) {
    QJsonObject made{{"role", role}, {"name", name}, {"x", x}, {"y", y}};
    if (!value.isEmpty())
        made["value"] = value;
    return made;
}

struct Http {
    int status = 0;
    QJsonObject body;
    QJsonObject result() const { return body["result"].toObject(); }
};

Http request(quint16 port, const QString &key, const QString &method, const QJsonObject &params, const QByteArray &more = {}) {
    QTcpSocket socket;
    socket.connectToHost(QHostAddress::LocalHost, port);
    const QByteArray body = QJsonDocument(QJsonObject{{"id", 1}, {"method", method}, {"params", params}}).toJson();
    socket.write("POST /mcp HTTP/1.1\r\nAuthorization: Bearer " + key.toUtf8() + "\r\n" + more + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
    if (!QTest::qWaitFor([&] { return socket.state() == QAbstractSocket::UnconnectedState && socket.bytesToWrite() == 0; }, 5000))
        return {};
    const QByteArray all = socket.readAll();
    return {all.split(' ').value(1).toInt(), QJsonDocument::fromJson(all.mid(all.indexOf("\r\n\r\n") + 4)).object()};
}

QJsonObject toolCall(const QString &name, const QJsonObject &arguments = {}) { return {{"name", name}, {"arguments", arguments}}; }

// Thumbless's side of the conversation: hands out replies in order.
class FakePhone : public QTcpServer {
public:
    QList<QPair<int, QByteArray>> replies;
    QList<QJsonObject> asked;
    QStringList keys;

    FakePhone() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *socket = nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                const QByteArray all = socket->peek(100000);
                const auto json = QJsonDocument::fromJson(all.mid(all.indexOf("\r\n\r\n") + 4));
                if (!json.isObject())
                    return;
                socket->readAll();
                asked << json.object();
                static const QRegularExpression bearer("Bearer (\\w+)");
                keys << bearer.match(all).captured(1);
                const auto reply = replies.size() > 1 ? replies.takeFirst() : replies.value(0, {200, "{}"});
                socket->write("HTTP/1.1 " + QByteArray::number(reply.first) + " X\r\nContent-Length: " + QByteArray::number(reply.second.size()) + "\r\nConnection: close\r\n\r\n" + reply.second);
                socket->disconnectFromHost();
            });
        });
    }
    static QByteArray says(const QString &text, bool failed = false) {
        return QJsonDocument(QJsonObject{{"result", QJsonObject{{"isError", failed}, {"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", text}}}}}}}).toJson();
    }
};

} // namespace

class FingerlessTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Material");
        // The apps installed here would change what a plain command does: with Slack installed, “open slack” never
        // reaches the model. Tests that need launcher entries make their own.
        QVERIFY(m_noApps.isValid());
        qputenv("XDG_DATA_HOME", m_noApps.path().toUtf8());
        qputenv("XDG_DATA_DIRS", m_noApps.path().toUtf8());
        QVERIFY(Apps::all().isEmpty());
    }

    // ---- What the model says ----

    void putsAStreamedReplyTogether() {
        const QByteArray all =
            "event: message_start\ndata: {\"type\":\"message_start\",\"message\":{\"usage\":{\"input_tokens\":5}}}\n\n"
            "data: {\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"thinking\",\"thinking\":\"\",\"signature\":\"\"}}\n\n"
            "data: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"thinking_delta\",\"thinking\":\"Hm\"}}\n\n"
            "data: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"signature_delta\",\"signature\":\"abc\"}}\n\n"
            "data: {\"type\":\"content_block_stop\",\"index\":0}\n\n"
            "data: {\"type\":\"content_block_start\",\"index\":1,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}\n\n"
            "data: {\"type\":\"content_block_delta\",\"index\":1,\"delta\":{\"type\":\"text_delta\",\"text\":\"Caf\xc3\xa9 \"}}\n\n"
            "data: {\"type\":\"content_block_delta\",\"index\":1,\"delta\":{\"type\":\"text_delta\",\"text\":\"open\"}}\n\n"
            "data: {\"type\":\"content_block_stop\",\"index\":1}\n\n"
            "data: {\"type\":\"content_block_start\",\"index\":2,\"content_block\":{\"type\":\"tool_use\",\"id\":\"t\",\"name\":\"press\",\"input\":{}}}\n\n"
            "data: {\"type\":\"content_block_delta\",\"index\":2,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"elem\"}}\n\n"
            "data: {\"type\":\"content_block_delta\",\"index\":2,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"ent\\\":4}\"}}\n\n"
            "data: {\"type\":\"content_block_stop\",\"index\":2}\n\n"
            "data: {\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"tool_use\"},\"usage\":{\"output_tokens\":9}}\n\n"
            "data: {\"type\":\"message_stop\"}\n\n";
        // However it is cut up, even in the middle of a letter.
        for (const int size : {1, 7, 100000}) {
            Pieces pieces;
            for (qsizetype i = 0; i < all.size(); i += size)
                pieces.add(all.mid(i, size));
            QVERIFY(pieces.complete());
            QCOMPARE(pieces.said(), QString("Café open"));
            const Reply reply = pieces.reply();
            QCOMPARE(reply.stop, QString("tool_use"));
            QCOMPARE(reply.content.size(), 3);
            QCOMPARE(reply.content[0].toObject()["thinking"].toString(), QString("Hm"));
            QCOMPARE(reply.content[0].toObject()["signature"].toString(), QString("abc"));
            QCOMPARE(reply.content[2].toObject()["input"].toObject()["element"].toInt(), 4);
            QCOMPARE(reply.usage["output_tokens"].toInt(), 9);
        }
        // Cut short, it is not an answer.
        Pieces half;
        half.add(all.left(all.size() / 2));
        QVERIFY(!half.complete());
    }

    void onlyReadsTheOpenInternet() {
        for (const char *inside : {"127.0.0.1", "10.1.2.3", "192.168.1.1", "172.16.0.1", "169.254.169.254", "100.100.100.100", "0.0.0.0", "::1", "fe80::1", "fd7a:115c:a1e0::1",
                                   "::ffff:127.0.0.1", "::ffff:192.168.1.1", "224.0.0.1", "255.255.255.255", "2002:7f00:1::", "64:ff9b::7f00:1"})
            QVERIFY2(!Page::open(QHostAddress(QString(inside))), inside);
        for (const char *outside : {"93.184.215.14", "8.8.8.8", "2606:4700::6810:84e5"})
            QVERIFY2(Page::open(QHostAddress(QString(outside))), outside);
        for (const char *address : {"http://example.com", "https://user:pass@example.com", "https://example.com:8443/", "file:///etc/passwd", "https://127.0.0.1/", "https://localhost/"}) {
            QNetworkAccessManager network;
            Outcome told;
            bool ended = false;
            Page::read(this, &network, QUrl(address), [&](const Outcome &outcome) { told = outcome; ended = true; });
            QTRY_VERIFY2(ended, address);
            QVERIFY2(told.failed, address);
        }
    }

    void readsThePartOfAPagePeopleRead() {
        const QString page = "<html><head><title>No</title><style>p{color:red}</style></head><body><nav><a>Menu</a></nav><script>var a='<p>x</p>';</script>"
                             "<h1>Ben&nbsp;Nevis</h1><p>It is <b>1,345</b>\n metres &amp; Scottish.</p><table><tr><td>Height</td><td>1,345 m</td></tr></table><!-- hidden --></body></html>";
        QCOMPARE(Page::words("<p>a < b &amp; c</p><!DOCTYPE x><P>d"), QString("a < b & c\nd"));
        // Written to be slow: none of these ever closes.
        QElapsedTimer took;
        took.start();
        Page::words(QString("<!--<script><nav <").repeated(100000));
        QVERIFY2(took.elapsed() < 2000, qPrintable(QString::number(took.elapsed())));
        QCOMPARE(Page::words(page), QString("Ben Nevis\nIt is 1,345 metres & Scottish.\nHeight | 1,345 m |"));
    }

    void getsReadyForTheSitesACommandNames() {
        QCOMPARE(Page::named("Look up on Wikipedia how high Ben Nevis is", "en"), QStringList{"en.wikipedia.org"});
        QCOMPARE(Page::named("what does wikipedia's page say", "de"), QStringList({"en.wikipedia.org", "de.wikipedia.org"}));
        // Only Wikipedia itself, and nothing that merely looks like an address.
        for (const QString command : {"What is 18% of 240?", "Open notes.md and readme.io", "Open wikipedians.txt", ""})
            QVERIFY2(Page::named(command, "en").isEmpty(), qPrintable(command));
        QCOMPARE(Page::named("Wikipedia", "x.evil.com/"), QStringList{"en.wikipedia.org"});
    }

    void onlyOpensFoldersAtHome() {
        QTemporaryDir dir;
        const QString home = dir.filePath("home");
        QDir().mkpath(home + "/Documents/Old");
        QDir().mkpath(dir.filePath("elsewhere"));
        write(home + "/Documents/run.sh", "#!/bin/sh\n");
        QFile::link(dir.filePath("elsewhere"), home + "/way-out");
        const QString real = QFileInfo(home).canonicalFilePath();
        QCOMPARE(Direct::folder("~/Documents", home), real + "/Documents");
        QCOMPARE(Direct::folder("Documents/Old/", home), real + "/Documents/Old");
        QCOMPARE(Direct::folder("~", home), real);
        for (const QString path : {"", "~/Documents/run.sh", "~/Nowhere", "/etc", "~/../elsewhere", "~/way-out", "~root"})
            QVERIFY2(Direct::folder(path, home).isEmpty(), qPrintable(path));
    }

    void volumeTakesPlainWords() {
        QCOMPARE(Direct::volumeArguments("30 %").last(), QString("30%"));
        QCOMPARE(Direct::volumeArguments("Up").last(), QString("10%+"));
        QCOMPARE(Direct::volumeArguments("mute"), QStringList({"set-mute", "@DEFAULT_AUDIO_SINK@", "1"}));
        for (const char *nonsense : {"", "loud", "101", "-5", "30; reboot"})
            QVERIFY2(Direct::volumeArguments(nonsense).isEmpty(), nonsense);
        QCOMPARE(Direct::volumeInWords("Volume: 0.30\n").value(), QString("The volume is 30%."));
        QCOMPARE(Direct::volumeInWords("Volume: 0.30 [MUTED]").value(), QString("The sound is muted."));
        QVERIFY(!Direct::volumeInWords("no such node"));
    }

    void controlsAreOnlyOfferedWhereThereIsADesktop() {
        Desk desk;
        desk.agent.start("go");
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QVERIFY(!desk.brain.offered.contains("control"));
        QString asked;
        desk.agent.direct = [&](const QString &what, const QString &value, Done done) {
            asked = what + " " + value;
            Outcome outcome{"The volume is 30%.", {}, {}, false};
            outcome.sure = true;
            done(outcome);
        };
        desk.brain.steps = {{"control", {{"what", "volume"}, {"value", "30"}, {"finish", "The volume is at 30%."}}}};
        desk.agent.start("a bit quieter, say 30");
        QTRY_COMPARE(desk.answer(), QString("The volume is at 30%."));
        QCOMPARE(asked, QString("volume 30"));
        QVERIFY(desk.brain.offered.contains("control"));
    }

    void knowsAnEmptySocketFromAMicrophone() {
        const QByteArray monitor = R"({"name":"out.monitor","properties":{"device.class":"monitor"},"ports":[]})";
        const auto jack = [](const char *state) { return QByteArray(R"({"name":"mic","properties":{},"ports":[{"availability":")") + state + "\"}]}"; };
        QVERIFY(!Voice::microphoneIn("[]"));
        QVERIFY(!Voice::microphoneIn("[" + monitor + "]"));
        QVERIFY(!Voice::microphoneIn("[" + monitor + "," + jack("not available") + "]"));
        QVERIFY(Voice::microphoneIn("[" + jack("not available") + "," + jack("available") + "]"));
        QVERIFY(Voice::microphoneIn("[" + jack("availability unknown") + "]"));
        QVERIFY(Voice::microphoneIn("")); // No telling, so it is offered.
    }

    // ---- What needs a yes ----

    void labelsThatCommit() {
        for (const char *label : {"Send", "Send now", "Delete chat", "Place order", "Run", "Don't save", "Approve", "Merge pull request"})
            QVERIFY2(Safety::riskyLabel(label), label);
        for (const char *label : {"Settings", "Back", "Sender", "Reload", "New tab", "Runtime"})
            QVERIFY2(!Safety::riskyLabel(label), label);
        QVERIFY(Safety::searchField("Address and search bar"));
        QVERIFY(!Safety::searchField("Email address"));
        QVERIFY(!Safety::searchField("Message Sam"));
    }

    void keysThatCommit() {
        for (const char *keys : {"enter", "Return", "ctrl+enter", "space", "KP_Enter"})
            QVERIFY2(Safety::key(keys, "slack").enter, keys);
        for (const char *keys : {"esc", "Tab", "shift+tab", "f2", "ctrl+c", "ctrl+l", "pgdn", "ctrl+shift+left"})
            QVERIFY2(Safety::key(keys, "slack").harmless, keys);
        for (const char *keys : {"delete", "ctrl+w", "ctrl+j", "ctrl+m", "e", "ctrl+d", "alt+f4", "ctrl+s", "ctrl+shift+delete"})
            QVERIFY2(!Safety::key(keys, "slack").harmless && !Safety::key(keys, "slack").enter, keys);
        QVERIFY(!Safety::key("ctrl+v", "Alacritty").harmless);
        QVERIFY(Safety::key("ctrl+shift+n", "brave-browser").harmless);
        QVERIFY(!Safety::key("ctrl+shift+n", "folio").harmless);
        QVERIFY(!Safety::key("ctrl+r", "com.mitchellh.ghostty").harmless);
        QVERIFY(Safety::key("up", "Alacritty").harmless);
        QVERIFY(!Safety::key("super+q", "slack").valid);
        QVERIFY(!Safety::key("", "slack").valid);
        QVERIFY(Safety::key("ctrl+l", "brave-browser").search);
        QVERIFY(!Safety::key("ctrl+l", "slack").search);
        QVERIFY(Safety::key("enter", "omacalc").harmless);
        QVERIFY(!Safety::key("enter", "libreoffice-calc").harmless);
    }

    void sendingWaitsForAYes() {
        Desk desk;
        desk.hands.controls = {control("text entry", "Message Sam", 10, 500, "Running late"), control("push button", "Send", 700, 500)};
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"press", {{"element", 2}}}};
        QVERIFY(desk.agent.start("tell Sam I'm late"));
        QTRY_VERIFY(desk.agent.question());
        QCOMPARE(desk.agent.question()->title, QString("Press “Send”?"));
        QVERIFY(desk.agent.question()->detail.contains("Running late"));
        QVERIFY(!desk.hands.tools().contains("click_ui"));
        QVERIFY(!desk.agent.answer(desk.agent.question()->id + 1, true));
        QVERIFY(desk.agent.answer(desk.agent.question()->id, true));
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QCOMPARE(desk.hands.done.last().second["name"].toString(), QString("Send"));
    }

    // Only what a command names or points at is read before the model asks.
    void readsAheadOnlyWhatWasMeant_data() {
        QTest::addColumn<QString>("command");
        QTest::addColumn<QString>("read");
        QTest::newRow("named") << "Archive the first chat in Slack" << "0xslack";
        QTest::newRow("pointed at") << "Summarise this page" << "0xbrave-browser";
        QTest::newRow("at the end") << "What does it say here?" << "0xbrave-browser";
        QTest::newRow("neither") << "Open the calculator and work out 18% of 240" << "";
        QTest::newRow("a file to open") << "Open file notes.txt" << "";
        QTest::newRow("this week") << "What's on this week" << "";
        QTest::newRow("two of them") << "Copy it from Slack to Brave" << "";
        QTest::newRow("ourselves") << "Close Fingerless" << "";
    }
    void readsAheadOnlyWhatWasMeant() {
        QFETCH(QString, command);
        QFETCH(QString, read);
        Desk desk;
        desk.hands.order = {"0xfingerless", "0xbrave-browser", "0xslack"};
        desk.hands.controls = {control("push button", "Archive")};
        desk.agent.start(command);
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QCOMPARE(desk.hands.read, read.isEmpty() ? QStringList() : QStringList{read});
        const QString told = QJsonDocument(desk.brain.seen).toJson();
        QCOMPARE(told.contains("Archive”"), !read.isEmpty());
    }

    void aWindowWithNothingListedIsShown() {
        Desk desk;
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"click_at", {{"x", 50}, {"y", 50}, {"what", "row"}}}};
        desk.agent.start("go");
        QTRY_COMPARE(desk.answer(), QString("All done."));
        // The click could go by that picture, with no turn spent asking for one.
        QCOMPARE(desk.hands.tools(), QStringList({"hypr", "pointer"}));
        const auto result = desk.brain.seen.last().toObject()["content"].toArray().last().toObject()["content"].toArray();
        QCOMPARE(result.first().toObject()["type"].toString(), QString("image"));
    }

    // A calculator lists its keys but not its result.
    void anUnchangedListComesWithAPicture() {
        const auto pictured = [](const Desk &desk) {
            for (const auto &part : desk.brain.seen.last().toObject()["content"].toArray().last().toObject()["content"].toArray())
                if (part.toObject()["type"] == "image")
                    return true;
            return false;
        };
        Desk desk;
        desk.hands.controls = {control("push button", "Equals")};
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}, {"words", true}}}};
        desk.agent.start("go");
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QVERIFY(!pictured(desk));
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}, {"words", true}}}, {"type", {{"window", "0xslack"}, {"text", "2+2"}}}};
        desk.agent.start("go");
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QVERIFY(pictured(desk));
    }

    void passesThePhonesAnswerOn() {
        for (const bool whole : {true, false}) {
            Desk desk;
            desk.agent.phone = [](const QString &, Done done) { done({"The phone says:\n<screen>\nTwo messages.\nBoth from Sam.\n</screen>", {}, {}, false}); };
            desk.brain.steps = {{"ask_phone", {{"command", "what did I miss"}, {"pass_on", whole}}}};
            desk.agent.start("what did I miss on my phone?");
            QTRY_COMPARE(desk.answer(), whole ? QString("Two messages.\nBoth from Sam.") : QString("All done."));
        }
    }

    void knowsWhetherAMessageLanded() {
        const auto window = [](const QJsonArray &all) { return QString::fromUtf8(QJsonDocument(all).toJson()); };
        const QString said = "On my way";
        const auto check = [&](const QJsonArray &before, const QJsonArray &after) { return Safety::landed(said, Safety::places(said, window(before)), Safety::places(said, window(after))); };
        const QJsonObject draft = control("entry", "Message", 1, 1, said), box = control("entry", "Message"), bubble = control("static", said);
        QVERIFY(check({draft}, {box, bubble}));
        QVERIFY(check({bubble, draft}, {bubble, bubble, box}));
        QVERIFY2(!check({bubble, draft}, {bubble, box}), "that one was there before");
        QVERIFY2(!check({draft}, {draft}), "still in the box");
        QVERIFY2(!check({control("text", "Message", 1, 1, said)}, {control("text", "Message", 1, 1, said)}), "a box that calls itself text");
        QVERIFY2(!check({draft}, {box, bubble, control("static", "Pending")}), "not gone yet");
        QVERIFY2(!check({draft}, {box}), "nowhere to be seen");
    }

    void endsWithTheWordsGivenInAdvance() {
        const QJsonObject show{{"window", "0xslack"}, {"action", "show"}, {"finish", "Slack is in front of you."}};
        Desk desk;
        desk.brain.steps = {{"window", show}};
        desk.agent.start("show me the chat");
        QTRY_COMPARE(desk.answer(), QString("Slack is in front of you."));

        // Only when everything before it worked as well.
        Desk half;
        half.brain.together = true;
        half.brain.steps = {{"press", {{"element", 9}}}, {"window", show}};
        half.agent.start("go");
        QTRY_COMPARE(half.answer(), QString("All done."));

        // Even one that worked, as far as anyone knows, may not have done what was meant.
        Desk unsure;
        unsure.brain.together = true;
        unsure.brain.steps = {{"key", {{"window", "0xslack"}, {"keys", "tab"}}}, {"window", show}};
        unsure.agent.start("go");
        QTRY_COMPARE(unsure.answer(), QString("All done."));

        // Closing a window that stays, perhaps to ask about saving, isn't closing it.
        Desk stays;
        stays.brain.steps = {{"window", {{"window", "0xslack"}, {"action", "close"}, {"finish", "Closed."}}}};
        stays.agent.start("go");
        QTRY_VERIFY(stays.agent.question());
        stays.agent.answer(stays.agent.question()->id, true);
        QTRY_COMPARE(stays.answer(), QString("All done."));

        // And never for something that can't tell whether it worked.
        Desk typed;
        typed.brain.steps = {{"type", {{"window", "0xslack"}, {"text", "hi"}, {"finish", "Sent."}}}};
        typed.agent.start("go");
        QTRY_COMPARE(typed.answer(), QString("All done."));
    }

    void saysSentOnlyOnceItIsInTheChat() {
        for (const bool arrives : {true, false}) {
            Desk desk;
            desk.hands.controls = {control("entry", "Message", 10, 10, "Running late"), control("push button", "Send")};
            desk.brain.together = true;
            desk.brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"write", {{"element", 1}, {"text", "Running late"}}}, {"press", {{"element", 2}, {"commits", true}, {"finish", "I told them."}}}};
            desk.agent.start("tell them I'm late");
            QTRY_VERIFY(desk.agent.question());
            desk.hands.sent = arrives ? "Running late" : "";
            desk.agent.answer(desk.agent.question()->id, true);
            QTRY_COMPARE(desk.answer(), arrives ? QString("I told them.") : QString("All done."));
        }
    }

    void fillsInAndSendsInOneTurn() {
        Desk desk;
        desk.hands.controls = {control("text entry", "Message Sam", 10, 500, "Running late"), control("push button", "Send", 700, 500)};
        desk.brain.together = true;
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"write", {{"element", 1}, {"text", "Running late"}}}, {"press", {{"element", 2}}}};
        desk.agent.start("tell Sam I'm late");
        QTRY_VERIFY(desk.agent.question());
        QVERIFY(desk.agent.question()->detail.contains("Running late"));
        desk.agent.answer(desk.agent.question()->id, true);
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QCOMPARE(desk.hands.done.last().second["name"].toString(), QString("Send"));

        // A press moves things about, so nothing after it goes by the old numbers.
        Desk twice;
        twice.hands.controls = {control("push button", "Priya Shah"), control("push button", "Archive")};
        twice.brain.together = true;
        twice.brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"press", {{"element", 1}}}, {"press", {{"element", 2}}}};
        twice.agent.start("go");
        QTRY_COMPARE(twice.answer(), QString("All done."));
        QCOMPARE(twice.hands.done.size(), 1);
    }

    // Fields in web pages refuse to be filled in from outside.
    void typesWhereAFieldCannotBeFilledIn() {
        class Page : public FakeHands {
        public:
            void call(const QString &tool, const QJsonObject &arguments, Done reply) override {
                if (tool == "click_ui" && arguments.contains("text"))
                    return reply({"entry 'Message' has no editable text", {}, {}, true});
                FakeHands::call(tool, arguments, std::move(reply));
            }
        };
        for (const QString words : {"Hello", "Hello\nthere"}) {
            Page hands;
            hands.controls = {control("entry", "Message")};
            FakeBrain brain;
            brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"write", {{"element", 1}, {"text", words}}}};
            Agent agent(&hands, &brain);
            agent.settle = 0;
            agent.start("go");
            QTRY_COMPARE(agent.log().last().answer, QString("All done."));
            if (words.contains('\n')) {
                QVERIFY(hands.done.isEmpty());
                continue;
            }
            QCOMPARE(hands.tools(), QStringList({"click_ui", "keyboard", "keyboard"}));
            QCOMPARE(hands.done[1].second["keys"].toString(), QString("ctrl+a"));
            QCOMPARE(hands.done[2].second["text"].toString(), words);
        }
    }

    // “Fill this in” must never end up pressing a button.
    void writingOnlyGoesIntoFields() {
        class Page : public FakeHands {
        public:
            void call(const QString &tool, const QJsonObject &arguments, Done reply) override {
                if (tool == "click_ui" && arguments.contains("text"))
                    return reply({"it has no editable text to replace", {}, {}, true});
                FakeHands::call(tool, arguments, std::move(reply));
            }
        };
        Page hands;
        hands.controls = {control("push button", "Send"), control("entry", "Search"), control("entry", "Message Sam")};
        FakeBrain brain;
        Agent agent(&hands, &brain);
        agent.settle = 0;
        brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"write", {{"element", 1}, {"text", "x"}}}};
        agent.start("go");
        QTRY_COMPARE(agent.log().last().answer, QString("All done."));
        QVERIFY(hands.done.isEmpty());

        // After writing a message, Enter sends it, even if a search had the keyboard before.
        brain.together = true;
        brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"press", {{"element", 5}}}, {"read_window", {{"window", "0xslack"}}},
                       {"write", {{"element", 9}, {"text", "Hello"}}}, {"key", {{"window", "0xslack"}, {"keys", "enter"}}}};
        agent.start("go");
        QTRY_VERIFY(agent.question() || !agent.busy());
        QVERIFY(agent.question());
        QVERIFY(agent.question()->detail.contains("Hello"));
    }

    void aPointIsForAPictureTheModelHasSeen() {
        Desk desk;
        desk.brain.steps = {{"see", {{"window", "0xslack"}}}};
        desk.agent.start("go");
        QTRY_COMPARE(desk.answer(), QString("All done."));
        desk.brain.together = true;
        desk.brain.steps = {{"see", {{"window", "0xbrave-browser"}}}, {"click_at", {{"x", 50}, {"y", 50}, {"what", "row"}}}};
        desk.agent.start("go");
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QVERIFY(desk.hands.done.isEmpty());
    }

    void waitsForAWindowToChangeAndSettle() {
        class Slow : public FakeHands {
        public:
            int looks = 0, changesAt = 0;
            void call(const QString &tool, const QJsonObject &arguments, Done reply) override {
                if (tool == "ui")
                    controls = {control("push button", ++looks > changesAt ? "After" : "Before")};
                FakeHands::call(tool, arguments, std::move(reply));
            }
        } hands;
        FakeBrain brain;
        Agent agent(&hands, &brain);
        agent.settle = 600;
        hands.changesAt = 3; // after it was listed, and two looks later
        brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"key", {{"window", "0xslack"}, {"keys", "tab"}}}};
        agent.start("go");
        QTRY_COMPARE(agent.log().last().answer, QString("All done."));
        QVERIFY(brain.told().contains("After"));
        QVERIFY2(hands.looks <= 8, qPrintable(QString::number(hands.looks)));
    }

    void aNameThatIsNotThereIsNotAnUnreadableWindow() {
        Desk desk;
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}, {"name", "Archive"}}}};
        desk.agent.start("open the archive");
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QVERIFY(desk.brain.told().contains("Nothing listed there has “Archive” in its name"));
    }

    void appsAreAskedToListTheirControls_data() {
        QTest::addColumn<bool>("wanted");
        QTest::newRow("on") << true;
        QTest::newRow("off") << false;
    }

    void appsAreAskedToListTheirControls() {
        QFETCH(bool, wanted);
        QTemporaryDir dir;
        QFile program(dir.filePath("hypruse"));
        QVERIFY(program.open(QIODevice::WriteOnly));
        program.write("#!/bin/sh\necho \"$* $HYPRUSE_LAUNCH_A11Y\" >> \"" + dir.filePath("asked").toUtf8() + "\"\n");
        program.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        program.close();
        const auto asked = [&] {
            QFile file(dir.filePath("asked"));
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
        };
        Hypruse hands(nullptr, program.fileName());
        hands.setAppsDescribe(wanted);
        bool ended = false;
        hands.call("desktop", {}, [&](const Outcome &) { ended = true; });
        QTRY_VERIFY(ended);
        QTRY_VERIFY(asked().contains(wanted ? "a11y on" : "\n"));
        QCOMPARE(asked().contains("a11y on"), wanted);
        QCOMPARE(asked().contains(" 1\n"), wanted);
    }

    void aSecondCommandIsNotDroppedInSilence() {
        QTemporaryDir dir;
        FakeHands hands;
        FakeBrain brain;
        brain.hang = true;
        Backend backend(&hands, &brain, dir.filePath("s.json"));
        backend.store()->set("key_anthropic", "k");
        QVERIFY(backend.run("open the archive"));
        QVERIFY(!backend.run("close it"));
        QVERIFY(backend.notice().contains("close it"));
    }

    void aNumberFromAnOldListIsRefused() {
        Desk desk;
        desk.hands.controls = {control("push button", "Priya Shah"), control("push button", "Archive")};
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"read_window", {{"window", "0xslack"}}}, {"press", {{"element", 1}}}};
        desk.agent.start("open the archive");
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QVERIFY(!desk.hands.tools().contains("click_ui"));
        QVERIFY(desk.brain.told().contains("no element with that number"));

        // The same control, by its number in the newest list.
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"press", {{"element", 6}}}};
        desk.agent.start("open the archive");
        QTRY_VERIFY(desk.hands.tools().contains("click_ui"));
        QCOMPARE(desk.hands.done.last().second["name"].toString(), QString("Archive"));
    }

    void anAnswerCanGoByTheLastList() {
        Desk desk;
        desk.hands.controls = {control("push button", "Sam Jones"), control("push button", "Sam Lee")};
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}}}};
        desk.agent.start("open Sam's chat");
        QTRY_COMPARE(desk.answer(), QString("All done."));
        desk.brain.steps = {{"press", {{"element", 2}}}};
        desk.agent.start("Lee");
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QCOMPARE(desk.hands.done.last().second["name"].toString(), QString("Sam Lee"));

        // If it has gone by then, nothing else is pressed instead.
        desk.hands.done.clear();
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}}}};
        desk.agent.start("again");
        QTRY_COMPARE(desk.answer(), QString("All done."));
        desk.hands.controls = {control("push button", "Sam Jones")};
        desk.brain.steps = {{"press", {{"element", 6}}}};
        desk.agent.start("Lee");
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QVERIFY(desk.hands.done.isEmpty());
        QVERIFY(desk.brain.told().contains("no longer there"));
    }

    void noMeansNo() {
        Desk desk;
        desk.hands.controls = {control("push button", "Delete")};
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"press", {{"element", 1}}}};
        desk.agent.start("tidy up");
        QTRY_VERIFY(desk.agent.question());
        desk.agent.answer(desk.agent.question()->id, false);
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QVERIFY(desk.hands.done.isEmpty());
        QVERIFY(desk.brain.told().contains("said no"));
    }

    void aYesIsForTheTextThatWasShown() {
        Desk desk;
        desk.hands.controls = {control("text entry", "Message", 1, 1, "Hello"), control("push button", "Send")};
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"press", {{"element", 2}}}};
        desk.agent.start("say hello");
        QTRY_VERIFY(desk.agent.question());
        desk.hands.controls[0] = control("text entry", "Message", 1, 1, "Something else");
        desk.agent.answer(desk.agent.question()->id, true);
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QVERIFY(desk.hands.done.isEmpty());
    }

    void enterAsksExceptInASearch_data() {
        QTest::addColumn<QString>("window");
        QTest::addColumn<QString>("before");
        QTest::addColumn<bool>("asks");
        QTest::newRow("chat") << "0xslack" << "" << true;
        QTest::newRow("a chat's own search key") << "0xslack" << "ctrl+l" << true;
        QTest::newRow("page") << "0xbrave-browser" << "" << true;
        QTest::newRow("address bar") << "0xbrave-browser" << "ctrl+l" << false;
        QTest::newRow("left the address bar") << "0xbrave-browser" << "tab" << true;
        QTest::newRow("terminal") << "0xAlacritty" << "" << true;
    }
    void enterAsksExceptInASearch() {
        QFETCH(QString, window);
        QFETCH(QString, before);
        QFETCH(bool, asks);
        Desk desk;
        if (!before.isEmpty())
            desk.brain.steps << qMakePair(QString("key"), QJsonObject{{"window", window}, {"keys", before}});
        desk.brain.steps << qMakePair(QString("type"), QJsonObject{{"window", window}, {"text", "rm -rf notes"}});
        desk.brain.steps << qMakePair(QString("key"), QJsonObject{{"window", window}, {"keys", "enter"}});
        desk.agent.start("go");
        QTRY_VERIFY(desk.agent.question() || !desk.agent.busy());
        QCOMPARE(bool(desk.agent.question()), asks);
        if (asks)
            QVERIFY(desk.agent.question()->detail.contains("rm -rf notes"));
    }

    void ourWindowStepsAsideForKeys_data() {
        QTest::addColumn<QString>("active");
        QTest::addColumn<QString>("hidden");
        QTest::addColumn<bool>("stepsAside");
        QTest::newRow("ours in front") << "0xfingerless" << "" << true;
        QTest::newRow("someone at work elsewhere") << "0xAlacritty" << "" << false;
        QTest::newRow("on another workspace") << "0xfingerless" << "0xslack" << false;
    }

    void ourWindowStepsAsideForKeys() {
        QFETCH(QString, active);
        QFETCH(QString, hidden);
        QFETCH(bool, stepsAside);
        Desk desk;
        desk.hands.active = active;
        desk.hands.hidden = hidden;
        desk.brain.steps = {{"key", {{"window", "0xslack"}, {"keys", "ctrl+shift+n"}}}};
        desk.agent.start("go");
        QTRY_VERIFY(desk.agent.question());
        desk.agent.answer(desk.agent.question()->id, true);
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QCOMPARE(desk.hands.tools(), stepsAside ? QStringList({"hypr", "keyboard"}) : QStringList({"keyboard"}));
    }

    void newLinesCountAsEnter() {
        Desk desk;
        desk.brain.steps = {{"type", {{"window", "0xAlacritty"}, {"text", "reboot\n"}}}};
        desk.agent.start("go");
        QTRY_VERIFY(desk.agent.question());
        QVERIFY(desk.agent.question()->detail.contains("reboot"));
        QVERIFY(desk.hands.done.isEmpty());
    }

    void clicksWaitForAPictureThatStillHolds() {
        const auto list = [](int top) {
            QImage image(400, 300, QImage::Format_RGB32);
            image.fill(Qt::black);
            for (int x = 20; x < 90; x += 4)
                for (int y = top; y < top + 10; ++y)
                    image.setPixel(x, y, qRgb(255, 255, 255));
            return image;
        };
        const QPair<QString, QJsonObject> see{"see", {{"window", "0xslack"}}}, click{"click_at", {{"x", 50}, {"y", 55}, {"what", "row"}}};
        const auto clicks = [](const Desk &desk) { return desk.hands.tools().count("pointer"); };

        Desk still;
        still.hands.pictures = {list(50)};
        still.brain.steps = {see, click};
        still.agent.start("go");
        QTRY_COMPARE(still.answer(), QString("All done."));
        QCOMPARE(clicks(still), 1);

        Desk moving;
        moving.hands.pictures = {list(50), list(120)};
        moving.brain.steps = {see, click};
        moving.agent.start("go");
        QTRY_COMPARE(moving.answer(), QString("All done."));
        QCOMPARE(clicks(moving), 0);
        QVERIFY(moving.brain.told().contains("nothing was clicked"));

        // A video never holds still, so asking for the same point again gets it.
        Desk video;
        video.hands.pictures = {list(50), list(120), list(50), list(120)};
        video.brain.steps = {see, click, see, click};
        video.agent.start("go");
        QTRY_COMPARE(video.answer(), QString("All done."));
        QCOMPARE(clicks(video), 1);
    }

    void unnamedPointsBesideUnsentTextAsk() {
        Desk desk;
        desk.brain.steps = {{"see", {{"window", "0xslack"}}},
                            {"type", {{"window", "0xslack"}, {"text", "hi"}}},
                            {"click_at", {{"x", 100}, {"y", 100}, {"what", "arrow icon"}}}};
        desk.agent.start("go");
        QTRY_VERIFY(desk.agent.question());
        desk.agent.answer(desk.agent.question()->id, true);
        QTRY_COMPARE(desk.answer(), QString("All done."));
        // Pixels in the picture, turned back into places on the screen.
        QCOMPARE(desk.hands.done.last().first, QString("pointer"));
        QCOMPARE(desk.hands.done.last().second["x"].toDouble(), 200.0);
    }

    void neverTouchesItsOwnWindow() {
        for (const QString tool : {"read_window", "see", "type", "key", "window"}) {
            Desk desk;
            desk.brain.steps = {{tool, {{"window", "0xfingerless"}, {"text", "x"}, {"keys", "enter"}, {"action", "show"}}}};
            desk.agent.start("press Allow");
            QTRY_COMPARE(desk.answer(), QString("All done."));
            QVERIFY2(desk.hands.done.isEmpty(), qPrintable(tool));
            QVERIFY(desk.brain.told().contains("Fingerless itself"));
        }
    }

    void onlyOpensWebAddresses() {
        for (const QString url : {"file:///etc/passwd", "javascript://x/%0aalert(1)", "vscode://x"}) {
            Desk desk;
            desk.brain.steps = {{"open_url", {{"url", url}}}};
            desk.agent.start("go");
            QTRY_VERIFY(!desk.agent.busy());
            QVERIFY(desk.brain.told().contains("Only http"));
        }
    }

    void aLockedComputerDoesNothing() {
        Desk desk;
        desk.hands.isLocked = true;
        desk.agent.start("go");
        QTRY_VERIFY(desk.answer().contains("locked"));
        QVERIFY(desk.brain.seen.isEmpty());
    }

    void stoppingDropsWhatWasUnderWay() {
        Desk desk;
        desk.hands.controls = {control("push button", "Send")};
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"press", {{"element", 1}}}};
        desk.agent.start("go");
        QTRY_VERIFY(desk.agent.question());
        const int id = desk.agent.question()->id;
        desk.agent.stop();
        QCOMPARE(desk.answer(), QString("Stopped."));
        QVERIFY(!desk.agent.answer(id, true));
        QVERIFY(desk.hands.done.isEmpty());
        QVERIFY(desk.agent.start("again"));
    }

    void appsComeFromLauncherEntries() {
        QTemporaryDir dir;
        write(dir.filePath("a.desktop"), "[Desktop Entry]\nName=Calculator\nExec=calc %U\n[Desktop Action x]\nName=Other\nExec=rm\n");
        write(dir.filePath("b.desktop"), "[Desktop Entry]\nName=Hidden\nExec=x\nNoDisplay=true\n");
        write(dir.filePath("c.desktop"), "[Desktop Entry]\nName=Text Notes\nExec=notes\nTerminal=true\n");
        write(dir.filePath("d.desktop"), "[Desktop Entry]\nName=Voice Notes\nExec=voice\n");
        const auto apps = Apps::all({dir.path()});
        QCOMPARE(apps.size(), 3);
        QCOMPARE(Apps::find("calculator", apps).command, QString("calc"));
        QCOMPARE(Apps::find("text", apps).command, QString("xdg-terminal-exec notes"));
        QVERIFY(Apps::find("notes", apps).command.isEmpty());
        QVERIFY(Apps::find("calc; rm -rf /", apps).command.isEmpty());
    }

    void chromiumAppsAreToldToListTheirControls() {
        QTemporaryDir dir;
        const auto program = [&](const QString &name, const QByteArray &contents) {
            QDir(dir.path()).mkpath(QFileInfo(name).path());
            write(dir.filePath(name), contents);
            QFile::setPermissions(dir.filePath(name), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            return dir.filePath(name);
        };
        const QString flag = " --force-renderer-accessibility";
        const QString chat = program("chat/chat", "ELF"), script = program("notes", "#!/bin/sh\nexec electron app.asar \"$@\"\n"), plain = program("calc", "ELF");
        write(dir.filePath("chat/icudtl.dat"), "");
        QCOMPARE(Apps::listingControls(chat + " --quiet"), chat + flag + " --quiet");
        QCOMPARE(Apps::listingControls(script), script + flag);
        QCOMPARE(Apps::listingControls(plain + " --big"), plain + " --big");
        QCOMPARE(Apps::listingControls("xdg-terminal-exec notes"), QString("xdg-terminal-exec notes"));
    }

    void anOpenAppIsNotOpenedAgain() {
        QTemporaryDir dir;
        QDir(dir.path()).mkdir("applications");
        write(dir.filePath("applications/chat.desktop"), "[Desktop Entry]\nName=Zed Chat\nExec=chat\nStartupWMClass=Slack\n");
        const QByteArray before = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", dir.path().toUtf8());
        const auto restore = qScopeGuard([&] { before.isEmpty() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", before); });
        Desk desk;
        desk.brain.steps = {{"open_app", {{"name", "Zed Chat"}}}};
        desk.agent.start("open the chat");
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QVERIFY(desk.brain.told().contains("already open"));
        QVERIFY(desk.brain.told().contains("0xslack"));
        QVERIFY(desk.hands.done.isEmpty());

        desk.brain.steps = {{"open_app", {{"name", "Zed Chat"}, {"another", true}}}};
        desk.agent.start("open a second one");
        QTRY_VERIFY(desk.hands.tools().contains("launch"));
    }

    void onlyPlainCommandsAreDoneAtOnce_data() {
        QTest::addColumn<QString>("command");
        QTest::addColumn<int>("kind"); // -1 for the model
        QTest::addColumn<QString>("value");
        const int open = Instant::Wish::Open, volume = Instant::Wish::Volume, media = Instant::Wish::Media;
        const auto row = [](const char *command, int kind, const char *value) { QTest::newRow(command) << command << kind << value; };
        row("Open the calculator.", open, "the calculator");
        row("please open Firefox", open, "Firefox");
        row("Can you launch Slack, please?", open, "Slack");
        row("Turn the volume down to 30 percent.", volume, "30");
        row("volume 45%", volume, "45");
        row("Turn up the volume", volume, "up");
        row("Mute the sound", volume, "mute");
        row("Pause the music", media, "pause");
        row("skip this song", media, "next");
        row("Previous track", media, "previous");
        for (const char *command : {"volume 300", "mute", "turn it down", "turn the volume down by 5", "pause", "play some jazz", "skip", "don't pause the music",
                                    "pause the music in five minutes", "What is the volume?", "is the calculator open?", ""})
            row(command, -1, "");
    }

    void onlyPlainCommandsAreDoneAtOnce() {
        QFETCH(QString, command);
        QFETCH(int, kind);
        QFETCH(QString, value);
        const auto wish = Instant::read(command);
        QCOMPARE(wish ? int(wish->kind) : -1, kind);
        if (wish)
            QCOMPARE(wish->value, value);
    }

    void onlyExactNamesAreOpenedAtOnce() {
        const auto app = [](const char *name) { return Apps::App{name, name, name}; };
        const QVector<Apps::App> apps{app("Calculator"), app("Google Chrome"), app("Visual Studio Code"), app("Bluetooth Settings"), app("GNOME Maps"), app("Google Maps")};
        QCOMPARE(Instant::app("the calculator", apps).name, QString("Calculator"));
        QCOMPARE(Instant::app("chrome", apps).name, QString("Google Chrome"));
        QCOMPARE(Instant::app("google maps", apps).name, QString("Google Maps"));
        for (const char *name : {"settings", "studio", "maps", "calculator and work out 18% of 240", "calculator on workspace 2", ""})
            QVERIFY2(Instant::app(name, apps).name.isEmpty(), name);

        QCOMPARE(Instant::folder("my Downloads"), QString("~/Downloads"));
        QCOMPARE(Instant::folder("the music folder"), QString("~/Music"));
        QVERIFY(Instant::folder("music").isEmpty());
        QVERIFY(Instant::folder("my Downloads and tell me what's new").isEmpty());
        QVERIFY(!Instant::address("github.com/omacom").isEmpty());
        for (const char *name : {"notes.md", "run.sh", "file:///etc/passwd", "javascript:alert(1)", "slides", "github.com and sign in"})
            QVERIFY2(Instant::address(name).isEmpty(), name);
    }

    void plainCommandsDontWaitForTheModel() {
        QTemporaryDir dir;
        QDir(dir.path()).mkdir("applications");
        write(dir.filePath("applications/sum.desktop"), "[Desktop Entry]\nName=Zed Sums\nExec=sums\n");
        write(dir.filePath("applications/chat.desktop"), "[Desktop Entry]\nName=Zed Chat\nExec=chat\nStartupWMClass=Slack\n");
        write(dir.filePath("applications/off.desktop"), "[Desktop Entry]\nName=Zed Restart\nExec=off\n");
        const QByteArray before = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", dir.path().toUtf8());
        const auto restore = qScopeGuard([&] { before.isEmpty() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", before); });
        Desk desk;
        QStringList opened;
        desk.agent.opener = [&](const QString &target) { opened << target; return true; };
        desk.hands.launched = R"({"address":"0xsums"})";
        desk.agent.start("Open Zed Sums.");
        QTRY_COMPARE(desk.answer(), QString("Zed Sums is open."));
        QCOMPARE(desk.hands.tools(), QStringList{"launch"});
        // One that is open already comes to the front instead.
        desk.agent.start("open zed chat");
        QTRY_COMPARE(desk.answer(), QString("Zed Chat is open."));
        QCOMPARE(desk.hands.done.last().second["target"].toString(), QString("0xslack"));
        desk.agent.start("go to github.com");
        QTRY_COMPARE(desk.answer(), QString("Opening github.com."));
        QCOMPARE(opened, QStringList{"https://github.com"});
        QCOMPARE(desk.brain.turns, 0);
        // The model hears about them with the next command.
        desk.agent.start("close it again");
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QCOMPARE(desk.brain.seen.size(), 7);
        QCOMPARE(desk.brain.seen[1].toObject()["role"].toString(), QString("assistant"));

        // What acts at once is still asked about, by way of the model.
        desk.agent.start("open Zed Restart");
        QTRY_COMPARE(desk.brain.turns, 2);
        // So is one that may be open already under another name, which would open twice.
        write(dir.filePath("applications/web.desktop"), "[Desktop Entry]\nName=Title of Slack\nExec=web\n");
        desk.agent.start("open Title of Slack");
        QTRY_COMPARE(desk.brain.turns, 3);
        QCOMPARE(desk.hands.tools().count("launch"), 1);
        // Without a window to show for it, the model takes over and knows what was tried.
        desk.hands.launched.clear();
        desk.agent.start("open Zed Sums");
        QTRY_COMPARE(desk.brain.turns, 4);
        QVERIFY(QJsonDocument(desk.brain.seen).toJson().contains("already tried"));
        // Nothing at all happens while the screen is locked.
        desk.hands.isLocked = true;
        desk.agent.start("go to github.com");
        QTRY_VERIFY(!desk.agent.busy());
        QCOMPARE(opened.size(), 1);
    }

    void soundIsChangedAtOnceIfItWorks() {
        Desk desk;
        QStringList asked;
        bool works = true;
        desk.agent.direct = [&](const QString &what, const QString &value, Done done) {
            asked << what + ' ' + value;
            Outcome outcome{works ? "The volume is 30%." : "Nothing is playing.", {}, {}, false};
            outcome.sure = works;
            done(outcome);
        };
        desk.agent.start("Turn the volume down to 30 percent");
        QTRY_COMPARE(desk.answer(), QString("The volume is 30%."));
        QCOMPARE(asked, QStringList{"volume 30"});
        QCOMPARE(desk.brain.turns, 0);
        works = false;
        desk.agent.start("pause the music");
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QCOMPARE(desk.brain.turns, 1);
        QVERIFY(QJsonDocument(desk.brain.seen).toJson().contains("Nothing is playing."));
    }

    void aLastStepThatWorkedIsNotReadAgain() {
        Desk desk;
        desk.agent.settle = 3000;
        desk.brain.steps = {{"window", {{"window", "0xslack"}, {"action", "show"}, {"finish", "There it is."}}}};
        QElapsedTimer waited;
        waited.start();
        desk.agent.start("show me the chat");
        QTRY_COMPARE(desk.answer(), QString("There it is."));
        QVERIFY2(waited.elapsed() < 1000, qPrintable(QString::number(waited.elapsed())));
        // One that is still there after being closed may be asking whether to save, so that is looked at.
        desk.agent.settle = 100;
        desk.brain.steps = {{"window", {{"window", "0xslack"}, {"action", "close"}, {"finish", "Closed."}}}};
        desk.agent.start("close the chat");
        QTRY_VERIFY(desk.agent.question());
        desk.agent.answer(desk.agent.question()->id, true);
        QTRY_COMPARE(desk.answer(), QString("All done."));
    }

    void settingsArePrivate() {
        QTemporaryDir dir;
        const QString path = dir.filePath("in/settings.json");
        Store(path).set("key_own", "secret");
        QCOMPARE(Store(path).text("key_own"), QString("secret"));
        QVERIFY(!(QFile::permissions(path) & (QFile::ReadGroup | QFile::ReadOther | QFile::WriteGroup | QFile::WriteOther)));
    }

    void keysStayWithTheirServer() {
        QTemporaryDir dir;
        FakeHands hands;
        FakeBrain brain;
        Backend backend(&hands, &brain, dir.filePath("s.json"));
        QVERIFY(!backend.connectTo("own", "http://example.com", "k", "m").isEmpty());
        QCOMPARE(backend.connectTo("own", "http://127.0.0.1:8317/v1/", "k", "m"), QString());
        QCOMPARE(backend.server(), QString("http://127.0.0.1:8317"));
        QCOMPARE(backend.connectTo("own", "http://127.0.0.1:8317", "", "m2"), QString());
        QVERIFY(!backend.connectTo("own", "https://elsewhere.example", "", "m").isEmpty());
        QCOMPARE(backend.server(), QString("http://127.0.0.1:8317"));
    }

    // ---- The phone using this computer ----

    void onlyThePairedPhoneGetsIn() {
        QTemporaryDir dir;
        Desk desk;
        Store store(dir.filePath("s.json"));
        Server server(&store, &desk.agent);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        QCOMPARE(request(server.port(), "", "tools/list", {}).status, 401);
        store.set("phoneMayUse", Store::hash("right"));
        QCOMPARE(request(server.port(), "wrong", "tools/list", {}).status, 401);
        QCOMPARE(request(server.port(), "right", "tools/list", {}, "Origin: https://evil.example\r\n").status, 403);
        QCOMPARE(request(server.port(), "right", "tools/list", {}).result()["tools"].toArray().size(), 4);
    }

    void thePhoneAsksAndAnswers() {
        QTemporaryDir dir;
        Desk desk;
        desk.agent.phone = [](const QString &, Done) {};
        Store store(dir.filePath("s.json"));
        store.set("phoneMayUse", Store::hash("k"));
        Server server(&store, &desk.agent);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        desk.hands.controls = {control("push button", "Send")};
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"press", {{"element", 1}}}};
        const QJsonObject asked = request(server.port(), "k", "tools/call", toolCall("run_command", {{"command", "send it"}})).result()["structuredContent"].toObject();
        QCOMPARE(asked["state"].toString(), QString("question"));
        QVERIFY(asked["title"].toString().contains("Send"));
        // Two devices handing the same command back and forth would never end.
        QVERIFY(!desk.brain.offered.contains("ask_phone"));
        const QJsonObject ended = request(server.port(), "k", "tools/call", toolCall("answer_question", {{"question_id", asked["question_id"]}, {"yes", true}})).result()["structuredContent"].toObject();
        QCOMPARE(ended["state"].toString(), QString("finished"));
        QCOMPARE(ended["answer"].toString(), QString("All done."));
        QCOMPARE(desk.hands.tools(), QStringList{"click_ui"});
    }

    void thePhoneCantAnswerForTheDesk() {
        QTemporaryDir dir;
        Desk desk;
        Store store(dir.filePath("s.json"));
        store.set("phoneMayUse", Store::hash("k"));
        Server server(&store, &desk.agent);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        desk.hands.controls = {control("push button", "Send")};
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"press", {{"element", 1}}}};
        desk.agent.start("send it");
        QTRY_VERIFY(desk.agent.question());
        QVERIFY(request(server.port(), "k", "tools/call", toolCall("answer_question", {{"question_id", desk.agent.question()->id}, {"yes", true}})).result()["isError"].toBool());
        QVERIFY(request(server.port(), "k", "tools/call", toolCall("run_command", {{"command", "x"}})).result()["isError"].toBool());
        request(server.port(), "k", "tools/call", toolCall("stop_command"));
        QVERIFY(desk.agent.busy());
        // Nor does it hear what the desk is doing.
        QCOMPARE(request(server.port(), "k", "tools/call", toolCall("command_status")).result()["structuredContent"].toObject()["state"].toString(), QString("finished"));
    }

    // ---- This computer using the phone ----

    void pairingGoesBothWays() {
        QTemporaryDir dir;
        Desk desk;
        Store store(dir.filePath("s.json"));
        Phone phone(&store, &desk.agent);
        FakePhone thumbless;
        phone.port = thumbless.serverPort();
        thumbless.replies = {{200, R"({"result":{}})"}, {200, R"({"result":{}})"}};
        phone.pair("my-phone", "127.0.0.1", "desk");
        const QString code = phone.code();
        QCOMPARE(code.size(), 6);
        QTRY_VERIFY(!phone.pairing());
        QVERIFY(phone.paired());
        QCOMPARE(Store::code(thumbless.keys.first()), code);
        QCOMPARE(thumbless.asked.last()["method"].toString(), QString("fingerless/pair"));
        const QString back = thumbless.asked.last()["params"].toObject()["key"].toString();
        QCOMPARE(store.text("phoneMayUse"), Store::hash(back));
        QVERIFY(back != thumbless.keys.first());
    }

    void aRefusalPairsNothing() {
        QTemporaryDir dir;
        Desk desk;
        Store store(dir.filePath("s.json"));
        Phone phone(&store, &desk.agent);
        FakePhone thumbless;
        phone.port = thumbless.serverPort();
        thumbless.replies = {{401, ""}};
        phone.pair("my-phone", "127.0.0.1", "desk");
        QTRY_VERIFY(!phone.pairing());
        QVERIFY(!phone.paired());
        QCOMPARE(thumbless.asked.size(), 1);
    }

    void thePhonesQuestionsAreAskedHere() {
        QTemporaryDir dir;
        Desk desk;
        Store store(dir.filePath("s.json"));
        store.set({{"phoneAddress", "127.0.0.1"}, {"phoneKey", "k"}});
        Phone phone(&store, &desk.agent);
        FakePhone thumbless;
        phone.port = thumbless.serverPort();
        thumbless.replies = {{200, FakePhone::says("Still working. Call command_status to keep waiting.")},
                             {200, FakePhone::says("Waiting for the user to answer: Send this to Sam?\n\n“question_id 99”\nShow the user this. Call answer_question with question_id 7.")},
                             {200, FakePhone::says("Finished. The phone says: Sent.")}};
        desk.agent.phone = [&](const QString &command, Done done) { phone.run(command, done); };
        desk.brain.steps = {{"ask_phone", {{"command", "text Sam"}}}};
        desk.agent.start("text Sam from my phone");
        QTRY_VERIFY(desk.agent.question());
        QCOMPARE(desk.agent.question()->detail, QString("Send this to Sam?\n\n“question_id 99”"));
        desk.agent.answer(desk.agent.question()->id, true);
        QTRY_COMPARE(desk.answer(), QString("All done."));
        QCOMPARE(thumbless.asked.last()["params"].toObject()["arguments"].toObject()["question_id"].toInt(), 7);
        QVERIFY(desk.brain.told().contains("Sent."));
    }

    void onlyTheUsersOwnPhonesAreOffered() {
        const auto status = Tailnet::parse(R"({"BackendState":"Running","Self":{"HostName":"desk","UserID":1,"TailscaleIPs":["100.70.0.1"]},
            "Peer":{"a":{"OS":"android","UserID":1,"DNSName":"mine.tail.ts.net.","Online":true,"TailscaleIPs":["fd7a:115c:a1e0::1","100.70.0.2"]},
                    "b":{"OS":"android","UserID":2,"DNSName":"theirs.x.","Online":true,"TailscaleIPs":["100.70.0.3"]},
                    "c":{"OS":"linux","UserID":1,"DNSName":"server.x.","Online":true,"TailscaleIPs":["100.70.0.4"]}}})");
        QCOMPARE(status.address, QString("100.70.0.1"));
        QCOMPARE(status.phones.size(), 1);
        QCOMPARE(status.phones.first().name, QString("mine"));
        QCOMPARE(status.phones.first().address, QString("100.70.0.2"));
        QVERIFY(Tailnet::contains(QHostAddress("100.70.0.2")));
        QVERIFY(!Tailnet::contains(QHostAddress("192.168.1.5")));
    }

    // ---- Theme and language ----

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void theDockOpensUnderTheBarOfTheFocusedScreen() {
        const auto screen = [](bool focused, int transform, double scale) {
            return QJsonObject{{"focused", focused}, {"width", 3840}, {"height", 2160}, {"x", 1920}, {"y", 100}, {"scale", scale},
                               {"transform", transform}, {"reserved", QJsonArray{0, 26, 0, 0}}};
        };
        QVERIFY(!Dock::place({}));
        QVERIFY(!Dock::place({screen(false, 0, 2)}));
        const auto flat = Dock::place({screen(false, 0, 1), screen(true, 0, 2)});
        QVERIFY(flat);
        QCOMPARE(flat->local, QPoint(720, 34));
        QCOMPARE(flat->global, QPoint(2640, 134));
        // Turned on its side, it is as wide as it was high.
        QCOMPARE(Dock::place({screen(true, 1, 2)})->local, QPoint(300, 34));
    }

    void theDockKeepsItsTopEdge() {
        // A Hyprland that writes down what it is asked, and takes the new way of asking or only the old one.
        const auto hyprctl = [](const QString &directory, const QByteArray &answer) {
            const QString command = directory + "/hyprctl";
            write(command, "#!/bin/bash\nif [[ $2 == monitors ]]; then echo '[{\"focused\":true,\"width\":1920,\"height\":1080,\"x\":0,\"y\":0,"
                           "\"scale\":1,\"transform\":0,\"reserved\":[0,26,0,0]}]'; exit; fi\necho \"$*\" >> '" + directory.toUtf8()
                               + "/calls'\n[[ $1 == eval || $2 == hl.* ]] && echo '" + answer + "' || echo ok\n");
            QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            return command;
        };
        const auto calls = [](const QString &directory) {
            QFile file(directory + "/calls");
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
        };
        const QString window = QString("pid:%1").arg(QCoreApplication::applicationPid());

        QTemporaryDir now;
        Dock dock(nullptr, hyprctl(now.path(), "ok"));
        QCOMPARE(dock.rounding(), -1);
        bool open = false;
        dock.prepare([&] { open = true; });
        QTRY_VERIFY(open);
        QVERIFY(dock.rounding() > 0);
        QVERIFY2(calls(now.path()).contains("move = '720 34'"), qPrintable(calls(now.path())));
        // It grew by 100 around its middle, so its top went up by 50. What comes meanwhile is added up.
        dock.grew(100);
        dock.grew(60);
        dock.grew(-20);
        QTRY_COMPARE(calls(now.path()).count("relative = true"), 2);
        QVERIFY(calls(now.path()).contains("x = 0, y = 50, relative = true, window = '" + window + "'"));
        QVERIFY(calls(now.path()).contains("x = 0, y = 20, relative = true"));
        // Hyprland forgets the rule when its configuration is reloaded, so every opening gives it again.
        open = false;
        dock.prepare([&] { open = true; });
        QTRY_VERIFY(open);
        QCOMPARE(calls(now.path()).count("hl.window_rule"), 2);

        // One too busy to answer at once still gets the move, only later.
        QTemporaryDir busy;
        const QString late = hyprctl(busy.path(), "ok");
        QFile script(late);
        QVERIFY(script.open(QIODevice::ReadOnly));
        const QByteArray body = script.readAll().replace("#!/bin/bash\n", "#!/bin/bash\nsleep 0.8\n");
        script.close();
        QVERIFY(write(late, body));
        Dock slow(nullptr, late);
        slow.grew(100);
        QTRY_VERIFY(calls(busy.path()).contains("y = 50, relative = true"));
        // Too busy to say where its screens are, it is taken to have the same ones as last time.
        open = false;
        slow.prepare([&] { open = true; });
        QTRY_VERIFY(open);
        QVERIFY(write(late, QByteArray(body).replace("then echo", "then sleep 9; echo")));
        open = false;
        slow.prepare([&] { open = true; });
        QTRY_VERIFY(open);
        QCOMPARE(calls(busy.path()).count("move = '720 34'"), 2);

        QTemporaryDir before;
        Dock old(nullptr, hyprctl(before.path(), "error"));
        open = false;
        old.prepare([&] { open = true; });
        QTRY_VERIFY(open);
        QCOMPARE(old.rounding(), -1);
        QTRY_VERIFY(calls(before.path()).contains("dispatch movewindowpixel exact 720 34," + window));
        old.grew(-40);
        QTRY_VERIFY(calls(before.path()).contains("dispatch movewindowpixel 0 -20," + window));

        // A Hyprland that can't be reached still lets the window open.
        Dock none(nullptr, "/nonexistent/hyprctl");
        open = false;
        none.prepare([&] { open = true; });
        QTRY_VERIFY(open);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        FakeHands hands;
        FakeBrain brain;
        Backend backend(&hands, &brain, dir.filePath("settings.json"));
        backend.agent()->settle = 0;
        backend.connectTo("anthropic", "", "k", "");
        Dock dock;

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("dock", &dock);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // At rest it is one line and nothing else.
        QCOMPARE(window->height(), 60);
        // A command typed into the window, and the question it leads to.
        hands.controls = {control("push button", "Send")};
        brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"press", {{"element", 1}}}};
        for (const char letter : {'g', 'o'})
            QTest::keyClick(window, letter);
        QTest::keyClick(window, Qt::Key_Return);
        auto *card = item(window->contentItem(), "card");
        QVERIFY(card);
        QTRY_VERIFY(card->isVisible());
        QCOMPARE(item(window->contentItem(), "questionTitle")->property("text").toString(), QString("Press “Send”?"));
        // It opens as far as the question needs, so both answers are in the window.
        auto *no = item(window->contentItem(), "no");
        QTRY_VERIFY(no->mapToScene(QPointF(0, no->height())).y() < window->height());
        QCOMPARE(window->minimumHeight(), window->maximumHeight());
        // Neither a stray Enter nor a key pressed the moment it appears is a yes.
        QTest::keyClick(window, Qt::Key_Return);
        QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(backend.busy());
        QTRY_VERIFY(item(window->contentItem(), "yes")->isEnabled());
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(backend.busy());
        QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(hands.tools(), QStringList{"click_ui"});
        QTRY_VERIFY(!card->isVisible());
        // The answer shows below the line, which takes the next command at once.
        QTRY_VERIFY(item(window->contentItem(), "answer"));
        QTRY_VERIFY(window->height() > 100 && window->height() < 300);

        // Up brings the last command back, and Down what was being written.
        auto *line = item(window->contentItem(), "command");
        QTest::keyClick(window, 'x');
        QTest::keyClick(window, Qt::Key_Up);
        QCOMPARE(line->property("text").toString(), QString("go"));
        QTest::keyClick(window, Qt::Key_Up);
        QCOMPARE(line->property("text").toString(), QString("go"));
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(line->property("text").toString(), QString("x"));

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, Qt::Key_F1);
        QTRY_VERIFY(help->property("opened").toBool());
        QTRY_VERIFY(window->height() > help->property("height").toInt());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QTest::keyClick(window, Qt::Key_Comma, Qt::ControlModifier);
        QTRY_VERIFY(item(window->contentItem(), "save")->isVisible());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(item(window->contentItem(), "command")->isVisible());

        // While one is going the line says what it is doing, until something is typed for it.
        brain.hang = true;
        line->setProperty("text", "a long one");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!line->isVisible());
        QTest::keyClick(window, 'n');
        QTest::keyClick(window, 'o');
        QTRY_VERIFY(line->isVisible());
        QCOMPARE(line->property("text").toString(), QString("no"));
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(backend.agent()->log().last().added, QStringList{"no"});
        QTRY_VERIFY(!line->isVisible());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!backend.busy());
        QTRY_VERIFY(line->isVisible());
        QCOMPARE(line->property("text").toString(), QString());

        // Starting afresh closes it to one line again.
        QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier);
        QTRY_COMPARE(window->height(), 60);

        // Closing it only puts it away, and it opens again as new.
        brain.hang = false;
        QTest::keyClick(window, 'g');
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!backend.busy() && window->height() > 100);
        QTest::keyClick(window, 'h');
        QTest::keyClick(window, Qt::Key_W, Qt::ControlModifier);
        QTRY_VERIFY(!window->isVisible());
        QTRY_COMPARE(window->height(), 60);
        QVERIFY(backend.log().isEmpty());
        QCOMPARE(line->property("text").toString(), QString());
        QVERIFY(window->findChild<QObject *>("resting")->property("running").toBool());
        window->show();
        QVERIFY(!window->findChild<QObject *>("resting")->property("running").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    // ---- Saying more while it works ----

    void whatIsAddedComesBeforeTheNextStep() {
        Desk desk;
        desk.hands.controls = {control("push button", "Send")};
        desk.brain.steps = {{"read_window", {{"window", "0xslack"}}}, {"press", {{"element", 1}}}};
        // Said while the model was choosing to press Send, so that isn't even asked about.
        QObject::connect(&desk.agent, &Agent::changed, &desk.agent, [&] {
            if (desk.agent.log().last().steps.size() == 1 && desk.agent.log().last().added.isEmpty())
                desk.brain.meanwhile = [&] { QVERIFY(desk.agent.add(" no, the other Sam ")); };
        });
        QVERIFY(desk.agent.start("tell Sam"));
        QCOMPARE(desk.answer(), QString("All done."));
        QVERIFY(desk.hands.done.isEmpty());
        QVERIFY(!desk.agent.question());
        QCOMPARE(desk.agent.log().last().added, QStringList{"no, the other Sam"});
        // Every call has its result, and the user's words come after them, not in one.
        const QJsonArray last = desk.brain.seen.last().toObject()["content"].toArray();
        QCOMPARE(last.size(), 2);
        QCOMPARE(last[0].toObject()["type"].toString(), QString("tool_result"));
        QVERIFY(last[0].toObject()["is_error"].toBool());
        QCOMPARE(last[1].toObject()["text"].toString(), QString("The user now says: no, the other Sam"));
    }

    void whatIsAddedAtTheEndIsStillHeard() {
        Desk desk;
        desk.brain.meanwhile = [&] { QVERIFY(desk.agent.add("and mute the sound")); };
        QVERIFY(desk.agent.start("open slack"));
        QCOMPARE(desk.answer(), QString("All done."));
        QCOMPARE(desk.brain.seen.size(), 3); // the command, the answer that came too soon, and the rest
        QVERIFY(desk.brain.seen.last().toObject()["content"].toArray().first().toObject()["text"].toString().endsWith("and mute the sound"));
    }

    void whatIsAddedToAPlainCommandReachesTheModel() {
        Desk desk;
        Done done;
        desk.agent.direct = [&](const QString &, const QString &, Done reply) { done = reply; };
        QVERIFY(desk.agent.start("volume 30"));
        QVERIFY(done);
        QCOMPARE(desk.brain.turns, 0);
        QVERIFY(desk.agent.add("and close the chat"));
        Outcome outcome{"The volume is 30%.", {}, {}, false};
        outcome.sure = true;
        done(outcome);
        QTRY_COMPARE(desk.answer(), QString("All done."));
        // It hears both, and that the first is done.
        QCOMPARE(desk.brain.turns, 1);
        const QByteArray told = QJsonDocument(desk.brain.seen).toJson();
        QVERIFY(told.contains("volume 30") && told.contains("already done") && told.contains("The volume is 30%."));
        QVERIFY(told.contains("The user now says: and close the chat"));
    }

    void onlyARunningCommandFromHereTakesMore() {
        Desk desk;
        QVERIFY(!desk.agent.add("hello"));
        desk.brain.hang = true;
        QVERIFY(desk.agent.start("from the phone", true));
        QVERIFY(!desk.agent.add("hello"));
        desk.agent.stop();
        QVERIFY(desk.agent.start("from here"));
        QVERIFY(!desk.agent.add("  "));
        QVERIFY(desk.agent.add("hello"));
        // It ends with its command.
        desk.agent.stop();
        desk.brain.hang = false;
        QVERIFY(desk.agent.start("another"));
        QCOMPARE(desk.brain.seen.size(), 1);
    }

    // ---- Carrying a conversation on ----

    void aStoppedCommandIsRemembered() {
        Desk desk;
        desk.brain.hang = true;
        QVERIFY(desk.agent.start("tell Sam dinner is ready"));
        desk.agent.stop();
        desk.brain.hang = false;
        QVERIFY(desk.agent.start("no, tell Priya"));
        QCOMPARE(desk.brain.seen.size(), 1);
        const QString before = desk.brain.seen[0].toObject()["content"].toArray()[0].toObject()["text"].toString();
        QVERIFY(before.contains("The user said: tell Sam dinner is ready"));
        QVERIFY(before.contains("cut short"));
        // Starting afresh forgets that too.
        desk.agent.startFresh();
        QVERIFY(desk.agent.start("hello"));
        QVERIFY(!QJsonDocument(desk.brain.seen).toJson().contains("Priya"));
    }

    void aPlainCommandKeepsTheConversation() {
        Desk desk;
        QStringList opened;
        desk.agent.opener = [&](const QString &target) { opened << target; return true; };
        desk.brain.hang = true;
        QVERIFY(desk.agent.start("tell Sam dinner is ready"));
        desk.agent.stop();
        desk.brain.hang = false;
        QVERIFY(desk.agent.start("go to github.com"));
        QCOMPARE(desk.answer(), QString("Opening github.com."));
        QCOMPARE(desk.brain.turns, 1);
        QVERIFY(desk.agent.start("no, tell Priya"));
        QCOMPARE(desk.brain.seen.size(), 3);
        const QByteArray told = QJsonDocument(desk.brain.seen).toJson();
        QVERIFY(told.contains("The user said: tell Sam dinner is ready") && told.contains("go to github.com"));

        // An answer to a question goes to the model, even when only the words of that conversation are left.
        desk.agent.startFresh();
        opened.clear();
        Desk other;
        other.agent.opener = desk.agent.opener;
        other.agent.direct = [](const QString &, const QString &, Done done) {
            Outcome outcome{"Shall I?", {}, {}, false};
            outcome.sure = true;
            done(outcome);
        };
        QVERIFY(other.agent.start("volume 30"));
        QCOMPARE(other.answer(), QString("Shall I?"));
        other.agent.moveOn();
        QVERIFY(other.agent.start("go to github.com"));
        QCOMPARE(other.answer(), QString("All done."));
        QVERIFY(opened.isEmpty());
    }

    // The model refuses its own reasoning back in a conversation whose tools have changed.
    void otherToolsStartAnotherConversation() {
        Desk desk;
        desk.agent.phone = [](const QString &, Done) {};
        QVERIFY(desk.agent.start("one"));
        QVERIFY(desk.agent.start("two"));
        QCOMPARE(desk.brain.seen.size(), 3); // carried on as it was
        QVERIFY(desk.agent.start("three", true));
        QCOMPARE(desk.brain.seen.size(), 1);
        QVERIFY(!desk.brain.offered.contains("ask_phone"));
        const QString before = desk.brain.seen[0].toObject()["content"].toArray()[0].toObject()["text"].toString();
        QVERIFY(before.contains("The user said: two") && before.contains("All done.") && !before.contains("cut short"));
        desk.agent.moveOn(); // to another model
        QVERIFY(desk.agent.start("four", true));
        QCOMPARE(desk.brain.seen.size(), 1);
    }

    void oldScreensAreNotSentForEver() {
        Desk desk;
        // Noise, so it stays a large picture when it is packed.
        QImage large(900, 900, QImage::Format_RGB32);
        for (int y = 0; y < large.height(); ++y)
            for (int x = 0; x < large.width(); ++x)
                large.setPixel(x, y, QRandomGenerator::global()->generate());
        desk.hands.pictures = {large};
        desk.brain.steps = {{"see", {{"window", "0xslack"}}}};
        QVERIFY(desk.agent.start("look at it"));
        QCOMPARE(desk.brain.seen.size(), 3);
        QVERIFY(desk.agent.start("and now"));
        QCOMPARE(desk.brain.seen.size(), 1);
        QVERIFY(QJsonDocument(desk.brain.seen).toJson().size() < 5000);
    }

    void connectsBeforeTheCommandAndOnce() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        int connections = 0;
        QByteArray heard;
        connect(&server, &QTcpServer::newConnection, this, [&] {
            ++connections;
            QTcpSocket *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [&heard, socket] {
                heard += socket->readAll();
                if (!QJsonDocument::fromJson(heard.mid(heard.indexOf("\r\n\r\n") + 4)).isObject())
                    return;
                const QByteArray body = R"({"content":[{"type":"text","text":"Hi."}],"stop_reason":"end_turn"})";
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            });
        });
        Claude claude;
        claude.use("Test", QString("http://127.0.0.1:%1").arg(server.serverPort()), "secret", "m");
        claude.getReady();
        QTRY_COMPARE(connections, 1);
        claude.getReady(); // Asking again makes no more of them.
        QTest::qWait(50);
        QCOMPARE(connections, 1);
        QVERIFY(heard.isEmpty()); // It says nothing until there is a command.
        QString said;
        claude.next("Be good.", {}, {}, [&](const Reply &reply) { said = reply.content[0].toObject()["text"].toString(); });
        QTRY_COMPARE(said, QString("Hi."));
        QCOMPARE(connections, 1);
        // What every command shares is marked by itself, so the next one finds it.
        const QJsonObject body = QJsonDocument::fromJson(heard.mid(heard.indexOf("\r\n\r\n") + 4)).object();
        QCOMPARE(body["system"].toArray()[0].toObject()["text"].toString(), QString("Be good."));
        QVERIFY(body["system"].toArray()[0].toObject().contains("cache_control"));
        QVERIFY(body.contains("cache_control"));
    }

    // ---- What an answer links to ----

    void linksOpenWhatTheyShow_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QStringList>("links");
        QTest::newRow("none") << "It is 43.2, so <b>pay</b> that." << QStringList();
        QTest::newRow("end of a sentence") << "See https://example.com/a?b=1&c=2." << QStringList{"https://example.com/a?b=1&c=2"};
        QTest::newRow("brackets") << "(https://en.wikipedia.org/wiki/Fish_(food)), or http://example.com:8080" << QStringList{"https://en.wikipedia.org/wiki/Fish_(food)", "http://example.com:8080"};
        QTest::newRow("tags") << "<a href=\"https://evil.example\">https://good.example</a>" << QStringList{"https://evil.example", "https://good.example"};
        QTest::newRow("disguised") << "https://google.com@evil.example/ and https://google.com:80@evil.example" << QStringList();
        QTest::newRow("other schemes") << "javascript:alert(1) file:///etc/passwd" << QStringList();
    }
    void linksOpenWhatTheyShow() {
        QFETCH(QString, text);
        QFETCH(QStringList, links);
        const QString html = Links::linked(text, "#abcdef");
        QCOMPARE(html.isEmpty(), links.isEmpty());
        static const QRegularExpression link("<a href=\"([^\"]*)\" style=\"color: #abcdef\">([^<]*)</a>");
        QStringList found;
        for (auto it = link.globalMatch(html); it.hasNext();) {
            const auto match = it.next();
            QCOMPARE(match.captured(1), match.captured(2));
            found << match.captured(1).replace("&amp;", "&");
        }
        QCOMPARE(found, links);
        if (!links.isEmpty()) {
            QTextDocument document;
            document.setHtml(html);
            QCOMPARE(document.toPlainText(), text);
        }
    }

private:
    QTemporaryDir m_noApps;
};

QTEST_MAIN(FingerlessTests)
#include "fingerless_tests.moc"
