// Windows backend (IP Helper API).
#include "Platform.h"

#include <QHostAddress>
#include <QSet>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <tlhelp32.h>

#include <vector>

namespace platform {

QHash<int, IfaceCounters> interfaceCounters()
{
    QHash<int, IfaceCounters> out;
    MIB_IF_TABLE2 *table = nullptr;
    if (GetIfTable2(&table) != NO_ERROR)
        return out;
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const MIB_IF_ROW2 &r = table->Table[i];
        out.insert(int(r.InterfaceIndex), {r.InOctets, r.OutOctets});
    }
    FreeMibTable(table);
    return out;
}

int internetRouteIndex()
{
    in_addr dst{};
    inet_pton(AF_INET, "1.1.1.1", &dst);
    DWORD idx = 0;
    if (GetBestInterface(dst.S_un.S_addr, &idx) != NO_ERROR)
        return -1;
    return int(idx);
}

template <typename Fn>
static void forEachAdapter(Fn fn)
{
    ULONG size = 16 * 1024;
    std::vector<unsigned char> buf;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 3 && rc == ERROR_BUFFER_OVERFLOW; ++attempt) {
        buf.resize(size);
        rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST, nullptr,
                                  reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buf.data()), &size);
    }
    if (rc != NO_ERROR)
        return;
    for (auto *a = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buf.data()); a; a = a->Next)
        fn(a);
}

QList<DnsServer> dnsServers()
{
    QList<DnsServer> result;
    forEachAdapter([&](IP_ADAPTER_ADDRESSES *a) {
        if (a->OperStatus != IfOperStatusUp)
            return;
        const QString scope = QString::fromWCharArray(a->FriendlyName);
        for (auto *d = a->FirstDnsServerAddress; d; d = d->Next) {
            const QHostAddress addr(d->Address.lpSockaddr);
            if (addr.isNull())
                continue;
            const DnsServer s{addr.toString(), scope};
            if (!result.contains(s))
                result.append(s);
        }
    });
    return result;
}

static QHash<qint64, QString> processTable()
{
    QHash<qint64, QString> names;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return names;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof pe;
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
        names.insert(qint64(pe.th32ProcessID), QString::fromWCharArray(pe.szExeFile));
    CloseHandle(snap);
    return names;
}

template <typename Getter>
static std::vector<unsigned char> fetchTable(Getter get)
{
    DWORD size = 0;
    std::vector<unsigned char> buf;
    DWORD rc = get(nullptr, &size);
    for (int attempt = 0; attempt < 3 && rc == ERROR_INSUFFICIENT_BUFFER; ++attempt) {
        buf.resize(size);
        rc = get(buf.data(), &size);
    }
    if (rc != NO_ERROR)
        buf.clear();
    return buf;
}

static QString tcpState(DWORD s)
{
    static const char *names[] = {"", "CLOSED", "LISTEN", "SYN_SENT", "SYN_RCVD", "ESTABLISHED", "FIN_WAIT1",
                                  "FIN_WAIT2", "CLOSE_WAIT", "CLOSING", "LAST_ACK", "TIME_WAIT", "DELETE_TCB"};
    return s < 13 ? QString::fromLatin1(names[s]) : QString();
}

static QString v4(DWORD networkOrder) { return QHostAddress(ntohl(networkOrder)).toString(); }
static QString v6(const UCHAR *bytes) { return QHostAddress(bytes).toString(); }
static quint16 port(DWORD p) { return ntohs(u_short(p)); }

QList<Connection> connections(bool *supported)
{
    *supported = true;
    const QHash<qint64, QString> names = processTable();
    QList<Connection> list;
    auto add = [&](const char *proto, QString la, quint16 lp, QString ra, quint16 rp, QString st, DWORD pid) {
        Connection c;
        c.proto = QString::fromLatin1(proto);
        c.localAddr = la;
        c.localPort = lp;
        if (rp != 0) {
            c.remoteAddr = ra;
            c.remotePort = rp;
        }
        c.state = st;
        c.pid = qint64(pid);
        c.process = names.value(c.pid);
        list.append(c);
    };

    auto tcp4 = fetchTable([](void *b, DWORD *s) { return GetExtendedTcpTable(b, s, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0); });
    if (!tcp4.empty()) {
        auto *t = reinterpret_cast<MIB_TCPTABLE_OWNER_PID *>(tcp4.data());
        for (DWORD i = 0; i < t->dwNumEntries; ++i) {
            const auto &r = t->table[i];
            add("TCP", v4(r.dwLocalAddr), port(r.dwLocalPort), v4(r.dwRemoteAddr), port(r.dwRemotePort), tcpState(r.dwState), r.dwOwningPid);
        }
    }
    auto tcp6 = fetchTable([](void *b, DWORD *s) { return GetExtendedTcpTable(b, s, FALSE, AF_INET6, TCP_TABLE_OWNER_PID_ALL, 0); });
    if (!tcp6.empty()) {
        auto *t = reinterpret_cast<MIB_TCP6TABLE_OWNER_PID *>(tcp6.data());
        for (DWORD i = 0; i < t->dwNumEntries; ++i) {
            const auto &r = t->table[i];
            add("TCP6", v6(r.ucLocalAddr), port(r.dwLocalPort), v6(r.ucRemoteAddr), port(r.dwRemotePort), tcpState(r.dwState), r.dwOwningPid);
        }
    }
    auto udp4 = fetchTable([](void *b, DWORD *s) { return GetExtendedUdpTable(b, s, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0); });
    if (!udp4.empty()) {
        auto *t = reinterpret_cast<MIB_UDPTABLE_OWNER_PID *>(udp4.data());
        for (DWORD i = 0; i < t->dwNumEntries; ++i) {
            const auto &r = t->table[i];
            add("UDP", v4(r.dwLocalAddr), port(r.dwLocalPort), QString(), 0, QString(), r.dwOwningPid);
        }
    }
    auto udp6 = fetchTable([](void *b, DWORD *s) { return GetExtendedUdpTable(b, s, FALSE, AF_INET6, UDP_TABLE_OWNER_PID, 0); });
    if (!udp6.empty()) {
        auto *t = reinterpret_cast<MIB_UDP6TABLE_OWNER_PID *>(udp6.data());
        for (DWORD i = 0; i < t->dwNumEntries; ++i) {
            const auto &r = t->table[i];
            add("UDP6", v6(r.ucLocalAddr), port(r.dwLocalPort), QString(), 0, QString(), r.dwOwningPid);
        }
    }
    return list;
}

QStringList processNames()
{
    QSet<QString> seen;
    for (const QString &n : processTable()) {
        QString s = n.toLower();
        if (s.endsWith(QLatin1String(".exe")))
            s.chop(4);
        seen.insert(s);
    }
    return QStringList(seen.begin(), seen.end());
}

QHash<int, QString> interfaceHints()
{
    // Adapter description: "WireGuard Tunnel", "Wintun Userspace Tunnel", "TAP-Windows Adapter V9", ...
    QHash<int, QString> hints;
    forEachAdapter([&](IP_ADAPTER_ADDRESSES *a) {
        const int idx = int(a->IfIndex ? a->IfIndex : a->Ipv6IfIndex);
        QString desc = QString::fromWCharArray(a->Description);
        if (a->IfType == IF_TYPE_IEEE80211)
            desc = QStringLiteral("Wi-Fi · ") + desc;
        hints.insert(idx, desc);
    });
    return hints;
}

} // namespace platform
