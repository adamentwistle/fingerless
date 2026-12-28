#include "page.h"

#include <QHostInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QTextDocumentFragment>
#include <QTimer>
#include <memory>

#include "tailnet.h"

namespace {

constexpr qint64 kMostBytes = 3 * 1024 * 1024;
constexpr int kMostWords = 24000; // characters
constexpr int kPatience = 8000;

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

QString words(const QString &html) {
    QString rest = html;
    static const QRegularExpression unseen("<(script|style|noscript|template|svg|nav|footer|form|iframe|head)\\b.*?</\\1\\s*>|<!--.*?-->",
                                           QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression images("<(img|input|link|meta|source)\\b[^>]*>", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression cells("</t[dh]\\s*>", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression ends("</?(p|div|li|tr|h[1-6]|section|article|ul|ol|table|dd|dt|blockquote|header|main|aside)\\b[^>]*>|<br\\b[^>]*>", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression tags("<[^>]*>");
    static const QRegularExpression spaces("[ \\t\\x{a0}\\x{200b}]+"), gaps("\\s*\\n\\s*");
    rest.remove(unseen).remove(images).replace(gaps, " ").replace(cells, " | ").replace(ends, "\n").remove(tags);
    // Only entities are left for this to turn into letters.
    QStringList lines;
    for (const QString &line : rest.split('\n')) {
        const QString plain = (line.contains('&') ? QTextDocumentFragment::fromHtml(line).toPlainText() : QString(line)).replace(spaces, " ").trimmed();
        if (!plain.isEmpty() && plain != "|")
            lines << plain;
    }
    return lines.join('\n');
}

void read(QObject *parent, QNetworkAccessManager *network, const QUrl &url, Done done) { get(parent, network, url, 5, std::move(done)); }

} // namespace Page
