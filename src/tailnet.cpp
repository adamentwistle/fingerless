#include "tailnet.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

namespace Tailnet {

static QString firstV4(const QJsonObject &node) {
    for (const auto &value : node["TailscaleIPs"].toArray())
        if (QHostAddress(value.toString()).protocol() == QAbstractSocket::IPv4Protocol)
            return value.toString();
    return {};
}

Status parse(const QByteArray &json) {
    const QJsonObject all = QJsonDocument::fromJson(json).object();
    Status status;
    if (all["BackendState"].toString() != "Running")
        return status;
    const QJsonObject self = all["Self"].toObject();
    status.name = self["HostName"].toString();
    status.address = firstV4(self);
    const QJsonValue me = self["UserID"];
    for (const auto &value : all["Peer"].toObject()) {
        const QJsonObject peer = value.toObject();
        // Shared devices belong to other people.
        if (peer["OS"].toString() != "android" || peer["UserID"] != me)
            continue;
        const Peer phone{peer["DNSName"].toString().section('.', 0, 0), firstV4(peer), peer["Online"].toBool()};
        if (!phone.address.isEmpty())
            status.phones << phone;
    }
    std::sort(status.phones.begin(), status.phones.end(), [](const Peer &a, const Peer &b) { return a.online != b.online ? a.online : a.name < b.name; });
    return status;
}

void ask(QObject *owner, std::function<void(const Status &)> done) {
    auto *process = new QProcess(owner);
    QObject::connect(process, &QProcess::finished, owner, [process, done] {
        process->deleteLater();
        done(parse(process->readAllStandardOutput()));
    });
    QObject::connect(process, &QProcess::errorOccurred, owner, [process, done](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        process->deleteLater();
        done({});
    });
    process->start("tailscale", {"status", "--json"});
}

bool contains(const QHostAddress &address) {
    return address.isInSubnet(QHostAddress("100.64.0.0"), 10) || address.isInSubnet(QHostAddress("fd7a:115c:a1e0::"), 48);
}

} // namespace Tailnet
