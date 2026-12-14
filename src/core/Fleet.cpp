#include "Fleet.h"

#include <QDateTime>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>

static bool isTailnet(const QHostAddress &a)
{
    QHostAddress v4 = a;
    bool ok = false;
    const quint32 raw = a.toIPv4Address(&ok); // ::ffff:100.x mapped addresses
    if (ok)
        v4 = QHostAddress(raw);
    return v4.isInSubnet(QHostAddress(QStringLiteral("100.64.0.0")), 10)
        || a.isInSubnet(QHostAddress(QStringLiteral("fd7a:115c:a1e0::")), 48);
}

static QVariantList reals(const QJsonArray &a)
{
    QVariantList l;
    l.reserve(a.size());
    for (const QJsonValue v : a)
        l.append(v.toDouble());
    return l;
}

Fleet::Fleet(SnapshotFn snapshot, QObject *parent)
    : QObject(parent)
    , m_snapshot(std::move(snapshot))
    , m_machines(new RowModel({"key", "name", "os", "ip", "self", "online", "sharing", "link", "relay", "rxRate", "txRate",
                               "rxHistory", "txHistory", "network", "tunnel", "tunnelActive", "exit", "exitIso", "apps",
                               "bypass", "conns", "age", "rank"}, this))
    , m_proxy(new SortFilterModel(m_machines, {"name", "ip", "os"}, this))
{
    m_proxy->setSortBy(QStringLiteral("rank"));
    m_proxy->setDescending(true);
    m_sharing = QSettings().value(QStringLiteral("fleet/sharing"), false).toBool();
    m_poll.setInterval(5000);
    m_poll.setTimerType(Qt::CoarseTimer);
    connect(&m_poll, &QTimer::timeout, this, &Fleet::poll);
}

void Fleet::setSharing(bool s)
{
    if (s == m_sharing)
        return;
    m_sharing = s;
    QSettings().setValue(QStringLiteral("fleet/sharing"), s);
    listen();
    emit sharingChanged();
}

void Fleet::shareForThisSession()
{
    if (m_sharing)
        return;
    m_sharing = true;
    listen();
    emit sharingChanged();
}

void Fleet::setWatching(bool w)
{
    if (w == m_watching)
        return;
    m_watching = w;
    if (w) {
        poll();
        m_poll.start();
    } else {
        m_poll.stop(); // hidden page: no polling
    }
    emit watchingChanged();
}

void Fleet::setTailnet(const QString &selfName, const QString &selfIp, const QString &selfOs, const QString &selfRelay, const QList<Peer> &peers)
{
    const bool ipChanged = selfIp != m_selfIp;
    m_selfName = selfName;
    m_selfIp = selfIp;
    m_selfOs = selfOs;
    m_selfRelay = selfRelay;
    m_peers = peers;
    if (ipChanged)
        listen();
    if (m_watching)
        rebuild();
}

// Bound to the Tailscale address only: nothing outside the tailnet can reach it, and requests
// from non-tailnet sources are refused anyway. Read-only, one fixed path.
void Fleet::listen()
{
    if (m_server) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
    if (!m_sharing) {
        m_shareState = tr("Off");
        emit sharingChanged();
        return;
    }
    if (m_selfIp.isEmpty()) {
        m_shareState = tr("Waiting for Tailscale");
        emit sharingChanged();
        return;
    }
    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket *s = m_server->nextPendingConnection()) {
            if (!isTailnet(s->peerAddress())) {
                s->abort();
                s->deleteLater();
                continue;
            }
            connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            QTimer::singleShot(3000, s, [s] { s->abort(); });
            connect(s, &QTcpSocket::readyRead, s, [this, s] {
                if (s->bytesAvailable() > 4096) {
                    s->abort();
                    return;
                }
                if (!s->canReadLine())
                    return;
                const QByteArray line = s->readLine();
                QByteArray status = "404 Not Found", body = "{}";
                if (line.startsWith("GET /v1/status ")) {
                    status = "200 OK";
                    body = QJsonDocument(m_snapshot()).toJson(QJsonDocument::Compact);
                }
                s->write("HTTP/1.1 " + status + "\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: "
                         + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                s->disconnectFromHost();
            });
        }
    });
    if (m_server->listen(QHostAddress(m_selfIp), kPort))
        m_shareState = tr("Sharing on %1:%2").arg(m_selfIp).arg(kPort);
    else
        m_shareState = m_server->errorString();
    emit sharingChanged();
}

void Fleet::poll()
{
    if (!m_net) {
        m_net = new QNetworkAccessManager(this);
        m_net->setTransferTimeout(2500);
    }
    for (const Peer &p : std::as_const(m_peers)) {
        if (!p.online || p.ip.isEmpty())
            continue;
        Remote &r = m_remote[p.id];
        if (r.inflight)
            continue; // slow peer: don't stack requests
        ++r.inflight;
        QUrl url;
        url.setScheme(QStringLiteral("http"));
        url.setHost(p.ip);
        url.setPort(kPort);
        url.setPath(QStringLiteral("/v1/status"));
        QNetworkRequest req(url);
        req.setTransferTimeout(2500);
        QNetworkReply *reply = m_net->get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply, id = p.id] {
            reply->deleteLater();
            Remote &r = m_remote[id];
            r.inflight = 0;
            const QJsonObject o = reply->error() == QNetworkReply::NoError ? QJsonDocument::fromJson(reply->readAll()).object() : QJsonObject();
            r.ok = o.value(QStringLiteral("app")).toString() == QLatin1String("egress");
            if (r.ok) {
                r.snap = o;
                r.at = QDateTime::currentMSecsSinceEpoch();
            }
            rebuild();
        });
    }
    rebuild();
}

void Fleet::updateSelf()
{
    if (m_watching)
        rebuild();
}

void Fleet::rebuild()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QList<RowModel::Row> rows;
    auto row = [&](const QString &key, const QString &name, const QString &os, const QString &ip, bool self, bool online, bool sharing,
                   const QString &link, const QString &relay, const QJsonObject &s, qint64 at, double rank) {
        QStringList apps;
        for (const QJsonValue v : s.value(QStringLiteral("topApps")).toArray())
            apps.append(v.toObject().value(QStringLiteral("name")).toString());
        rows.append({key, name, os.toLower(), ip, self, online, sharing, link, relay, s.value(QStringLiteral("rx")).toDouble(),
                     s.value(QStringLiteral("tx")).toDouble(), reals(s.value(QStringLiteral("rxHistory")).toArray()),
                     reals(s.value(QStringLiteral("txHistory")).toArray()), s.value(QStringLiteral("link")).toString(),
                     s.value(QStringLiteral("tunnel")).toString(), s.value(QStringLiteral("tunnelActive")).toBool(),
                     s.value(QStringLiteral("exitCountry")).toString(), s.value(QStringLiteral("exitIso")).toString(), apps.join(QStringLiteral(", ")),
                     s.value(QStringLiteral("bypass")).toInt(), s.value(QStringLiteral("conns")).toInt(),
                     at ? int((now - at) / 1000) : -1, rank});
    };

    const QJsonObject self = m_snapshot();
    row(QStringLiteral("self"), m_selfName.isEmpty() ? self.value(QStringLiteral("host")).toString() : m_selfName,
        m_selfOs.isEmpty() ? self.value(QStringLiteral("os")).toString() : m_selfOs, m_selfIp, true, true, true, QStringLiteral("self"),
        m_selfRelay, self, now, 1e9);

    int sharingCount = 0;
    QVariantList graph;
    graph.append(QVariantMap{{"key", "self"}, {"kind", "self"}, {"label", m_selfName}, {"os", m_selfOs.toLower()}});
    QHash<QString, int> derps;
    // Group the ring by link type (direct, relayed, idle, offline), then by name.
    QList<Peer> ordered = m_peers;
    auto linkRank = [](const Peer &p) { return !p.online ? 3 : !p.active ? 2 : p.direct ? 0 : 1; };
    std::sort(ordered.begin(), ordered.end(), [&](const Peer &a, const Peer &b) {
        return linkRank(a) != linkRank(b) ? linkRank(a) < linkRank(b) : a.name < b.name;
    });
    for (const Peer &p : std::as_const(ordered)) {
        const Remote r = m_remote.value(p.id);
        const bool sharing = p.online && r.ok && now - r.at < 20000;
        sharingCount += sharing;
        const QString link = !p.online ? QStringLiteral("offline") : !p.active ? QStringLiteral("idle") : p.direct ? QStringLiteral("direct") : QStringLiteral("relay");
        row(p.id, p.name, p.os, p.ip, false, p.online, sharing, link, p.relay, sharing ? r.snap : QJsonObject(), sharing ? r.at : 0,
            (p.online ? 1e6 : 0) + (sharing ? 1e5 : 0) + (p.active ? 1e4 : 0));
        QString via;
        if (link == QLatin1String("relay") && !p.relay.isEmpty()) {
            via = QStringLiteral("derp:") + p.relay;
            derps[via]++;
        }
        graph.append(QVariantMap{{"key", p.id}, {"kind", "peer"}, {"label", p.name}, {"os", p.os.toLower()}, {"link", link}, {"via", via},
                                 {"sharing", sharing}, {"rate", sharing ? r.snap.value(QStringLiteral("rx")).toDouble() + r.snap.value(QStringLiteral("tx")).toDouble() : p.rx + p.tx}});
    }
    for (auto it = derps.cbegin(); it != derps.cend(); ++it)
        graph.append(QVariantMap{{"key", it.key()}, {"kind", "derp"}, {"label", tr("DERP %1").arg(it.key().mid(5))}, {"count", it.value()}});

    m_machines->apply(rows);
    if (graph != m_graph || sharingCount != m_sharingCount) {
        m_graph = graph;
        m_sharingCount = sharingCount;
        emit graphChanged();
    }
}
