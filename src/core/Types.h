#pragma once

#include <QHash>
#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>

struct IfaceCounters {
    quint64 rx = 0;
    quint64 tx = 0;
};

struct IfaceInfo {
    int index = 0;
    QString name;       // OS name: en0, utun4, wlan0, "ethernet_32768"
    QString human;      // friendly name (Windows alias, otherwise same as name)
    QString hint;       // hardware port / adapter description (Wi-Fi, WireGuard Tunnel, ...)
    int type = 0;       // QNetworkInterface::InterfaceType
    bool up = false;
    bool routable = false; // has an address that is not link-local / loopback
    QStringList addrs;     // non link-local addresses
};

struct DnsServer {
    QString server;
    QString scope; // split-DNS domain (macOS), link name (Linux), adapter (Windows); empty = default
    bool operator==(const DnsServer &o) const { return server == o.server && scope == o.scope; }
};

struct Connection {
    QString proto;       // TCP, UDP, TCP6, UDP6
    QString localAddr;
    quint16 localPort = 0;
    QString remoteAddr;  // empty when not connected (listening / unconnected UDP)
    quint16 remotePort = 0;
    QString state;
    qint64 pid = -1;
    QString process;
    QString iface;       // interface carrying the flow when the OS reports it (macOS)
    qint64 rxBytes = -1; // cumulative bytes for this flow, -1 when the OS does not report it
    qint64 txBytes = -1;
};

// What a VPN client reports about itself through its own CLI (best effort, per provider).
struct ProviderStatus {
    QString id;
    int connected = -1;   // -1 unknown, 0 disconnected, 1 connected
    QString server;       // relay / gateway / hostname
    QString location;     // "Sweden, Gothenburg" as the client reports it
    QString endpoint;     // server IP when known (geo-located by Monitor)
    QString detail;       // extra state: "Meshnet on", "3 of 5 peers connected"
    bool operator==(const ProviderStatus &o) const = default;
};

struct NetSample {
    qint64 msecs = 0;                     // monotonic
    QHash<int, IfaceCounters> counters;   // by interface index
    bool slow = false;                    // fields below are only filled on slow ticks
    QList<IfaceInfo> ifaces;
    int routeIndex = -1;                  // interface that carries traffic to the internet
    QList<DnsServer> dns;
    QStringList processes;                // lower-case executable names
};

Q_DECLARE_METATYPE(NetSample)
Q_DECLARE_METATYPE(QList<Connection>)
Q_DECLARE_METATYPE(QList<ProviderStatus>)
