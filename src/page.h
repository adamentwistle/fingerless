#pragma once

#include <QHostAddress>
#include <QString>
#include <QUrl>

#include "hands.h"

class QObject;
class QNetworkAccessManager;

// Reads a public web page for its words, without the browser: no cookies, no
// sign-ins, and nothing on the user's own network.
namespace Page {

// Whether an address belongs to the open internet, and not to this computer or a network it is on.
bool open(const QHostAddress &address);
// The words of a page, without its scripts, styles and menus.
QString words(const QString &html);

void read(QObject *parent, QNetworkAccessManager *network, const QUrl &url, Done done);
// The sites a command names, which read_page is likely to be asked for. Only Wikipedia so far: anything
// that merely looks like an address, such as notes.md, would mean contacting a stranger for nothing.
QStringList named(const QString &command, const QString &language);
// Connects to a site without asking it for anything, so the page read soon after doesn't wait for that.
void warm(QObject *parent, QNetworkAccessManager *network, const QString &host);

} // namespace Page
