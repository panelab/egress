// Linux and Android backend.
#include "Platform.h"

#include <QFile>
#include <QHostAddress>
#include <QRegularExpression>
#include <QSet>
#include <QtEndian>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <net/if.h>
#include <unistd.h>

namespace platform {

static QByteArray readFile(const char *path)
{
    QFile f(QString::fromLatin1(path));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll(); // /proc files report size 0, readAll reads until EOF
}

QHash<int, IfaceCounters> interfaceCounters()
{
    // /proc/net/dev: "  eth0: rxBytes rxPackets ... (8 rx fields) txBytes ..."
    QHash<int, IfaceCounters> out;
    const QList<QByteArray> lines = readFile("/proc/net/dev").split('\n');
    for (qsizetype i = 2; i < lines.size(); ++i) {
        const QByteArray &line = lines[i];
        const int colon = line.indexOf(':');
        if (colon < 0)
            continue;
        const QByteArray name = line.left(colon).trimmed();
        const QList<QByteArray> f = line.mid(colon + 1).simplified().split(' ');
        if (f.size() < 9)
            continue;
        if (const unsigned idx = if_nametoindex(name.constData()))
            out.insert(int(idx), {f[0].toULongLong(), f[8].toULongLong()});
    }
    return out;
}

int internetRouteIndex()
{
    const QByteArray out = run(QStringLiteral("ip"), {QStringLiteral("route"), QStringLiteral("get"), QStringLiteral("1.1.1.1")});
    const QList<QByteArray> words = out.simplified().split(' ');
    for (qsizetype i = 0; i + 1 < words.size(); ++i)
        if (words[i] == "dev")
            if (const unsigned idx = if_nametoindex(words[i + 1].constData()))
                return int(idx);

    // Fallback: default route in /proc/net/route (no policy routing awareness).
    const QList<QByteArray> lines = readFile("/proc/net/route").split('\n');
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QList<QByteArray> f = lines[i].simplified().split(' ');
        if (f.size() > 2 && f[1] == "00000000")
            if (const unsigned idx = if_nametoindex(f[0].constData()))
                return int(idx);
    }
    return -1;
}

QList<DnsServer> dnsServers()
{
    QList<DnsServer> result;
    bool stub = false;
    for (const QByteArray &raw : readFile("/etc/resolv.conf").split('\n')) {
        const QByteArray line = raw.simplified();
        if (!line.startsWith("nameserver "))
            continue;
        const QString server = QString::fromLatin1(line.mid(11));
        if (server.startsWith(QLatin1String("127.0.0.53")))
            stub = true;
        else
            result.append({server, QString()});
    }
    if (stub) {
        // systemd-resolved: "Link 3 (wlan0): 192.168.1.1 fe80::1" / "Global: 1.1.1.1"
        const QByteArray out = run(QStringLiteral("resolvectl"), {QStringLiteral("dns")});
        static const QRegularExpression head(QStringLiteral("^(Global|Link \\d+ \\(([^)]+)\\)):\\s*(.*)$"));
        for (const QByteArray &raw : out.split('\n')) {
            const auto m = head.match(QString::fromUtf8(raw.trimmed()));
            if (!m.hasMatch())
                continue;
            const QString scope = m.captured(2);
            for (const QString &s : m.captured(3).split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
                const DnsServer d{s, scope};
                if (!result.contains(d))
                    result.append(d);
            }
        }
    }
    return result;
}

static QString decodeAddr(const QByteArray &hex, bool v6)
{
    // The kernel prints each 32-bit word of the network-order address as a native integer.
    if (!v6) {
        const quint32 word = hex.toUInt(nullptr, 16);
        quint8 b[4];
        std::memcpy(b, &word, 4);
        return QHostAddress(qFromBigEndian<quint32>(b)).toString();
    }
    Q_IPV6ADDR a;
    for (int w = 0; w < 4; ++w) {
        const quint32 word = hex.mid(w * 8, 8).toUInt(nullptr, 16);
        std::memcpy(&a.c[w * 4], &word, 4);
    }
    QHostAddress addr(a);
    bool ok = false;
    const quint32 v4 = addr.toIPv4Address(&ok); // ::ffff:a.b.c.d
    return ok ? QHostAddress(v4).toString() : addr.toString();
}

static QString tcpState(int st)
{
    static const char *names[] = {"", "ESTABLISHED", "SYN_SENT", "SYN_RECV", "FIN_WAIT1", "FIN_WAIT2",
                                  "TIME_WAIT", "CLOSE", "CLOSE_WAIT", "LAST_ACK", "LISTEN", "CLOSING"};
    return st > 0 && st < 12 ? QString::fromLatin1(names[st]) : QString();
}

// socket inode -> pid, by walking /proc/<pid>/fd. Only the user's processes are readable without root.
static QHash<quint64, qint64> socketOwners()
{
    QHash<quint64, qint64> owners;
    DIR *proc = opendir("/proc");
    if (!proc)
        return owners;
    char path[64];
    char link[64];
    while (dirent *pe = readdir(proc)) {
        if (pe->d_name[0] < '0' || pe->d_name[0] > '9')
            continue;
        std::snprintf(path, sizeof path, "/proc/%s/fd", pe->d_name);
        DIR *fds = opendir(path);
        if (!fds)
            continue;
        const qint64 pid = std::atoll(pe->d_name);
        while (dirent *fe = readdir(fds)) {
            if (fe->d_name[0] == '.')
                continue;
            std::snprintf(path, sizeof path, "/proc/%s/fd/%s", pe->d_name, fe->d_name);
            const ssize_t n = readlink(path, link, sizeof link - 1);
            if (n > 9 && std::strncmp(link, "socket:[", 8) == 0) {
                link[n] = 0;
                owners.insert(std::strtoull(link + 8, nullptr, 10), pid);
            }
        }
        closedir(fds);
    }
    closedir(proc);
    return owners;
}

static QString processName(qint64 pid, QHash<qint64, QString> &cache)
{
    auto it = cache.find(pid);
    if (it != cache.end())
        return *it;
    char path[64];
    std::snprintf(path, sizeof path, "/proc/%lld/comm", static_cast<long long>(pid));
    const QString name = QString::fromUtf8(readFile(path).trimmed());
    cache.insert(pid, name);
    return name;
}

QList<Connection> connections(bool *supported)
{
    struct Table { const char *path; const char *proto; bool v6; bool tcp; };
    static const Table tables[] = {
        {"/proc/net/tcp", "TCP", false, true},  {"/proc/net/tcp6", "TCP6", true, true},
        {"/proc/net/udp", "UDP", false, false}, {"/proc/net/udp6", "UDP6", true, false},
    };
    QList<Connection> list;
    bool anyReadable = false;
    QHash<quint64, qint64> owners;
    bool ownersLoaded = false;
    QHash<qint64, QString> names;
    QHash<quint64, qsizetype> byInode; // TCP sockets, for byte counters from ss

    for (const Table &t : tables) {
        const QByteArray data = readFile(t.path);
        if (data.isEmpty())
            continue;
        anyReadable = true;
        if (!ownersLoaded) {
            owners = socketOwners();
            ownersLoaded = true;
        }
        const QList<QByteArray> lines = data.split('\n');
        for (qsizetype i = 1; i < lines.size(); ++i) {
            const QList<QByteArray> f = lines[i].simplified().split(' ');
            if (f.size() < 10)
                continue;
            const QList<QByteArray> local = f[1].split(':');
            const QList<QByteArray> remote = f[2].split(':');
            if (local.size() != 2 || remote.size() != 2)
                continue;
            Connection c;
            c.proto = QString::fromLatin1(t.proto);
            c.localAddr = decodeAddr(local[0], t.v6);
            c.localPort = quint16(local[1].toUInt(nullptr, 16));
            const quint16 rport = quint16(remote[1].toUInt(nullptr, 16));
            if (rport != 0) {
                c.remoteAddr = decodeAddr(remote[0], t.v6);
                c.remotePort = rport;
            }
            const int st = f[3].toInt(nullptr, 16);
            c.state = t.tcp ? tcpState(st) : (rport ? QStringLiteral("CONNECTED") : QString());
            const quint64 inode = f[9].toULongLong();
            if (t.tcp && inode)
                byInode.insert(inode, list.size());
            const auto owner = owners.find(inode);
            if (owner != owners.end()) {
                c.pid = *owner;
                c.process = processName(c.pid, names);
            }
            list.append(c);
        }
    }
    *supported = anyReadable; // Android 10+ denies /proc/net to apps

    // Per-socket byte counters (TCP_INFO) via ss: "... ino:123 ..." then "\t... bytes_sent:1 bytes_received:2 ..."
    if (!byInode.isEmpty()) {
        const QByteArray out = run(QStringLiteral("ss"), {QStringLiteral("-tineH")});
        qsizetype cur = -1;
        for (const QByteArray &line : out.split('\n')) {
            if (line.isEmpty())
                continue;
            if (line.at(0) != ' ' && line.at(0) != '\t') {
                cur = -1;
                const int at = line.indexOf(" ino:");
                if (at >= 0)
                    cur = byInode.value(line.mid(at + 5, line.indexOf(' ', at + 5) - at - 5).toULongLong(), -1);
                continue;
            }
            if (cur < 0)
                continue;
            for (const QByteArray &tok : line.simplified().split(' ')) {
                if (tok.startsWith("bytes_received:"))
                    list[cur].rxBytes = tok.mid(15).toLongLong();
                else if (tok.startsWith("bytes_sent:"))
                    list[cur].txBytes = tok.mid(11).toLongLong();
            }
        }
    }
    return list;
}

QStringList processNames()
{
    QSet<QString> seen;
    DIR *proc = opendir("/proc");
    if (!proc)
        return {};
    char path[64];
    while (dirent *pe = readdir(proc)) {
        if (pe->d_name[0] < '0' || pe->d_name[0] > '9')
            continue;
        std::snprintf(path, sizeof path, "/proc/%s/comm", pe->d_name);
        const QByteArray name = readFile(path).trimmed();
        if (!name.isEmpty())
            seen.insert(QString::fromUtf8(name).toLower());
    }
    closedir(proc);
    return QStringList(seen.begin(), seen.end());
}

QHash<int, QString> interfaceHints()
{
    QHash<int, QString> hints;
    DIR *dir = opendir("/sys/class/net");
    if (!dir)
        return hints;
    char path[300];
    while (dirent *e = readdir(dir)) {
        if (e->d_name[0] == '.')
            continue;
        const unsigned idx = if_nametoindex(e->d_name);
        if (!idx)
            continue;
        std::snprintf(path, sizeof path, "/sys/class/net/%s/wireless", e->d_name);
        if (access(path, F_OK) == 0) {
            hints.insert(int(idx), QStringLiteral("Wi-Fi"));
            continue;
        }
        std::snprintf(path, sizeof path, "/sys/class/net/%s/tun_flags", e->d_name);
        if (access(path, F_OK) == 0)
            hints.insert(int(idx), QStringLiteral("TUN/TAP"));
    }
    closedir(dir);
    return hints;
}

} // namespace platform
