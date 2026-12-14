#pragma once

#include "RowModel.h"
#include "SortFilterModel.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>

#include <functional>

class QNetworkAccessManager;
class QTcpServer;

// Machines on the tailnet. Each machine running Egress with sharing on (or `--headless`) serves
// a read-only stats snapshot on its Tailscale address; this side polls online peers while the
// Machines page is open and builds the topology diagram (direct vs DERP-relayed paths).
class Fleet : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool sharing READ sharing WRITE setSharing NOTIFY sharingChanged)
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)
    Q_PROPERTY(SortFilterModel *machines READ machines CONSTANT)
    Q_PROPERTY(QVariantList graph READ graph NOTIFY graphChanged)     // topology nodes
    Q_PROPERTY(QString shareState READ shareState NOTIFY sharingChanged)
    Q_PROPERTY(int sharingCount READ sharingCount NOTIFY graphChanged)

public:
    static constexpr quint16 kPort = 47760;

    struct Peer {
        QString id, name, os, ip;
        bool online = false, active = false, direct = false, exitNode = false;
        QString relay, curAddr;
        double rx = 0, tx = 0;
    };
    using SnapshotFn = std::function<QJsonObject()>;

    explicit Fleet(SnapshotFn snapshot, QObject *parent = nullptr);

    bool sharing() const { return m_sharing; }
    void setSharing(bool s);
    void shareForThisSession(); // headless: on, without changing the saved preference
    bool watching() const { return m_watching; }
    void setWatching(bool w);
    SortFilterModel *machines() const { return m_proxy; }
    QVariantList graph() const { return m_graph; }
    QString shareState() const { return m_shareState; }
    int sharingCount() const { return m_sharingCount; }

    // From Tailscale status (GUI thread)
    void setTailnet(const QString &selfName, const QString &selfIp, const QString &selfOs, const QString &selfRelay, const QList<Peer> &peers);
    // Fresh local numbers for this machine's card
    void updateSelf();

signals:
    void sharingChanged();
    void watchingChanged();
    void graphChanged();

private:
    void listen();
    void poll();
    void rebuild();

    SnapshotFn m_snapshot;
    bool m_sharing = false;
    bool m_watching = false;
    QString m_shareState;
    QTcpServer *m_server = nullptr;
    QNetworkAccessManager *m_net = nullptr;
    QTimer m_poll;

    QString m_selfName, m_selfIp, m_selfOs, m_selfRelay;
    QList<Peer> m_peers;
    struct Remote { QJsonObject snap; qint64 at = 0; bool ok = false; int inflight = 0; };
    QHash<QString, Remote> m_remote; // by peer id
    RowModel *m_machines;
    SortFilterModel *m_proxy;
    QVariantList m_graph;
    int m_sharingCount = 0;
};
