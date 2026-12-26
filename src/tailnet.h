#pragma once

#include <QHostAddress>
#include <QObject>
#include <QVector>
#include <functional>

// What Tailscale knows: this computer's address and the user's phones.
namespace Tailnet {

struct Peer {
    QString name, address;
    bool online = false;
};
struct Status {
    QString name, address; // this computer; empty when Tailscale is off
    QVector<Peer> phones;
};

Status parse(const QByteArray &json);
void ask(QObject *owner, std::function<void(const Status &)> done);

// Tailscale's own ranges, which it doesn't let anyone else's traffic claim.
bool contains(const QHostAddress &address);

} // namespace Tailnet
