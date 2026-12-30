#include "page.h"

#include <QHostInfo>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSet>
#include <QSslConfiguration>
#include <QStringDecoder>
#include <QTextDocumentFragment>
#include <QTimer>

#include "tailnet.h"

namespace {

constexpr qint64 kMostBytes = 2 * 1024 * 1024;
constexpr int kMostWords = 24000; // characters
constexpr int kPatience = 8000; // for the next bit of it
constexpr int kLongest = 15000; // for all of it

Outcome bad(const QString &why) { return {why + " Open it in the browser instead.", {}, {}, true}; }

void get(QObject *parent, QNetworkAccessManager *network, const QUrl &url, int hops, Done done) {
    if (url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty() || (url.port() != -1 && url.port() != 443))
        return done(bad("Only ordinary https pages can be read this way."));
    QHostInfo::lookupHost(url.host(), parent, [=](const QHostInfo &host) {
        if (host.addresses().isEmpty())
            return done(bad("That site couldn't be found."));
        for (const QHostAddress &address : host.addresses())
            if (!Page::open(address))
                return done(bad("That address is on a private network."));
        QNetworkRequest request(url);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
        request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
        request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
        request.setRawHeader("User-Agent", "Mozilla/5.0 (X11; Linux x86_64) Fingerless");
        request.setRawHeader("Accept", "text/html,text/plain;q=0.9");
        request.setTransferTimeout(kPatience);
        auto *reply = network->get(request);
        QTimer::singleShot(kLongest, reply, &QNetworkReply::abort);
        QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
            if (got > kMostBytes)
                reply->abort();
        });
        QObject::connect(reply, &QNetworkReply::finished, parent, [=] {
            reply->deleteLater();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QUrl next = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
            // Every hop is checked like the first, or a public page could point inside.
            if (status >= 300 && status < 400 && next.isValid())
                return hops > 0 ? get(parent, network, url.resolved(next), hops - 1, done) : done(bad("That page keeps sending on to others."));
            if (reply->error() != QNetworkReply::NoError || status != 200)
                return done(bad(QString("The site didn't give the page (%1).").arg(status)));
            const QString type = reply->header(QNetworkRequest::ContentTypeHeader).toString().toLower();
            if (!type.startsWith("text/"))
                return done(bad("That isn't a page of text."));
            const QByteArray body = reply->readAll();
            QStringDecoder decoder = type.contains("charset=") ? QStringDecoder(type.section("charset=", 1).section(';', 0, 0).remove('"').trimmed().toUtf8().constData())
                                                              : QStringDecoder::decoderForHtml(body);
            if (!decoder.isValid())
                decoder = QStringDecoder(QStringDecoder::Utf8);
            const QString text = decoder(body), words = type.startsWith("text/html") ? Page::words(text) : text.trimmed();
            if (words.size() < 200)
                return done(bad("There was next to nothing to read there, so it may only work in a browser."));
            done({"From " + url.toString() + ":\n<screen>\n" + words.left(kMostWords) + (words.size() > kMostWords ? "\n(There is more.)" : "") + "\n</screen>", {}, {}, false});
        });
    });
}

} // namespace

namespace Page {

bool open(const QHostAddress &address) {
    bool isFour = false;
    const quint32 four = address.toIPv4Address(&isFour); // also for one wrapped in IPv6
    const QHostAddress plain = isFour ? QHostAddress(four) : address;
    if (plain.isLoopback() || plain.isPrivateUse() || plain.isLinkLocal() || plain.isMulticast() || plain.isUniqueLocalUnicast() || plain.isSiteLocal() || plain.isBroadcast()
        || Tailnet::contains(plain))
        return false;
    if (isFour)
        return (four >> 24) != 0 && !plain.isInSubnet(QHostAddress("100.64.0.0"), 10) && !plain.isInSubnet(QHostAddress("192.0.0.0"), 24) && !plain.isInSubnet(QHostAddress("198.18.0.0"), 15)
               && (four >> 28) != 15;
    // Global addresses, leaving out those that carry an IPv4 one inside.
    return plain.isInSubnet(QHostAddress("2000::"), 3) && !plain.isInSubnet(QHostAddress("2002::"), 16) && !plain.isInSubnet(QHostAddress("2001::"), 32);
}

// One pass from start to end, because a page could be written to make anything cleverer take for ever.
QString words(const QString &html) {
    static const QSet<QString> unseen{"script", "style", "noscript", "template", "svg", "nav", "footer", "form", "iframe", "head"};
    static const QSet<QString> breaks{"p",  "div", "li", "tr", "h1",         "h2",     "h3",   "h4",    "h5", "h6", "section", "article",
                                      "ul", "ol",  "br", "dd", "dt",         "table",  "main", "aside", "header", "blockquote"};
    QString text;
    QSet<QString> endless; // opened and never closed, so there is no use looking again
    qsizetype at = 0;
    while (at < html.size()) {
        const qsizetype open = html.indexOf('<', at);
        text += QStringView(html).mid(at, (open < 0 ? html.size() : open) - at).toString().replace('\n', ' ');
        if (open < 0)
            break;
        if (QStringView(html).mid(open, 4) == QStringLiteral("<!--")) {
            const qsizetype end = endless.contains("!--") ? -1 : html.indexOf("-->", open + 4);
            if (end < 0)
                endless << "!--";
            at = end < 0 ? open + 4 : end + 3;
            continue;
        }
        qsizetype letter = open + 1;
        const bool closing = letter < html.size() && html[letter] == '/';
        letter += closing;
        const qsizetype start = letter;
        while (letter < html.size() && letter - start < 12 && html[letter].isLetterOrNumber())
            ++letter;
        const QString name = html.mid(start, letter - start).toLower();
        if (name.isEmpty()) { // “a < b” is just words.
            text += closing || (letter < html.size() && html[letter] == '!') ? "" : "<";
            const qsizetype end = closing || (letter < html.size() && html[letter] == '!') ? html.indexOf('>', letter) : -1;
            at = end < 0 ? open + 1 : end + 1;
            continue;
        }
        qsizetype end = html.indexOf('>', letter);
        if (end < 0)
            break;
        if (!closing && unseen.contains(name) && !endless.contains(name)) {
            const qsizetype close = html.indexOf("</" + name, end, Qt::CaseInsensitive);
            if (close < 0)
                endless << name;
            else
                end = qMax(end, html.indexOf('>', close));
        }
        if (closing && (name == "td" || name == "th"))
            text += " | ";
        else if (breaks.contains(name))
            text += '\n';
        at = end + 1;
    }
    static const QRegularExpression spaces("[ \\t\\r\\x{a0}\\x{200b}]+");
    QStringList lines;
    for (const QString &line : text.split('\n')) {
        // Only entities are left for this to turn into letters.
        const QString plain = (line.contains('&') ? QTextDocumentFragment::fromHtml(QString(line).replace('<', "&lt;")).toPlainText() : QString(line)).replace(spaces, " ").trimmed();
        if (!plain.isEmpty() && plain != "|")
            lines << plain;
    }
    return lines.join('\n');
}

void read(QObject *parent, QNetworkAccessManager *network, const QUrl &url, Done done) { get(parent, network, url, 5, std::move(done)); }

QStringList named(const QString &command, const QString &language) {
    static const QRegularExpression wikipedia("\\bwikipedia\\b", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression code("^[a-z]{2,3}$");
    if (!wikipedia.match(command).hasMatch())
        return {};
    QStringList hosts{"en.wikipedia.org"};
    if (code.match(language).hasMatch() && language != "en")
        hosts << language + ".wikipedia.org";
    return hosts;
}

void warm(QObject *parent, QNetworkAccessManager *network, const QString &host) {
    // Checked like a page, so nothing on the user's own network is ever touched.
    QHostInfo::lookupHost(host, parent, [network, host](const QHostInfo &found) {
        if (found.addresses().isEmpty())
            return;
        for (const QHostAddress &address : found.addresses())
            if (!open(address))
                return;
        // The offer a page request makes, or the connection is never used for it.
        QSslConfiguration offer = QSslConfiguration::defaultConfiguration();
        offer.setAllowedNextProtocols({QSslConfiguration::ALPNProtocolHTTP2, QSslConfiguration::NextProtocolHttp1_1});
        network->connectToHostEncrypted(host, 443, offer);
    });
}

} // namespace Page
