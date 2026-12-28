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

} // namespace Page
