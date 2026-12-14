#include "Platform.h"

#include <QHash>
#include <QSet>

#include <libproc.h>

#include <net/if.h>
#include <net/route.h>
#include <sys/socket.h>
#include <sys/sysctl.h>

namespace platform {

QHash<int, IfaceCounters> interfaceCounters()
{
    // NET_RT_IFLIST2 gives 64-bit counters (getifaddrs' if_data wraps at 4 GiB).
    int mib[6] = {CTL_NET, PF_ROUTE, 0, 0, NET_RT_IFLIST2, 0};
    size_t len = 0;
    if (sysctl(mib, 6, nullptr, &len, nullptr, 0) < 0)
        return {};
    len += len / 8; // interfaces can appear between the two calls
    QByteArray buf(qsizetype(len), Qt::Uninitialized);
    if (sysctl(mib, 6, buf.data(), &len, nullptr, 0) < 0)
        return {};

    QHash<int, IfaceCounters> out;
    const char *p = buf.constData();
    const char *end = p + len;
    while (p + sizeof(if_msghdr) <= end) {
        auto *ifm = reinterpret_cast<const if_msghdr *>(p);
        if (ifm->ifm_msglen == 0)
            break;
        if (ifm->ifm_type == RTM_IFINFO2) {
            auto *m2 = reinterpret_cast<const if_msghdr2 *>(p);
            out.insert(m2->ifm_index, {m2->ifm_data.ifi_ibytes, m2->ifm_data.ifi_obytes});
        }
        p += ifm->ifm_msglen;
    }
    return out;
}

int internetRouteIndex()
{
    // Asks the kernel which interface reaches a public host: catches full-tunnel VPNs that
    // install 0/1 + 128/1 routes instead of replacing the default route.
    const QByteArray out = run(QStringLiteral("/sbin/route"), {QStringLiteral("-n"), QStringLiteral("get"), QStringLiteral("1.1.1.1")});
    for (const QByteArray &line : out.split('\n')) {
        const QByteArray t = line.trimmed();
        if (t.startsWith("interface:")) {
            const QByteArray name = t.mid(10).trimmed();
            const unsigned idx = if_nametoindex(name.constData());
            return idx ? int(idx) : -1;
        }
    }
    return -1;
}

QList<DnsServer> dnsServers()
{
    // Parse the main "DNS configuration" block of scutil (skip the duplicated scoped section).
    const QByteArray out = run(QStringLiteral("/usr/sbin/scutil"), {QStringLiteral("--dns")});
    QList<DnsServer> result;
    QString domain;
    for (const QByteArray &raw : out.split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.startsWith("DNS configuration (for scoped"))
            break;
        if (line.startsWith("resolver #")) {
            domain.clear();
        } else if (line.startsWith("domain")) {
            domain = QString::fromUtf8(line.mid(line.indexOf(':') + 1).trimmed());
        } else if (line.startsWith("nameserver[")) {
            DnsServer d{QString::fromUtf8(line.mid(line.indexOf(':') + 1).trimmed()), domain};
            if (!result.contains(d))
                result.append(d);
        }
    }
    return result;
}

// nettop endpoint: "192.168.1.5:443", "2405:acc0::1.443" (IPv6 uses '.' before the port), "*:*", "*.*"
static void splitEndpoint(const QString &ep, bool v6, QString *addr, quint16 *port)
{
    const int sep = ep.lastIndexOf(v6 ? QLatin1Char('.') : QLatin1Char(':'));
    QString a = sep < 0 ? ep : ep.left(sep);
    const int pct = a.indexOf(QLatin1Char('%'));
    if (pct >= 0)
        a.truncate(pct);
    *addr = a == QLatin1String("*") ? QString() : a;
    *port = sep < 0 ? 0 : ep.mid(sep + 1).toUShort();
}

// nettop cuts names at 15 characters ("Google Chrome H"). Resolve the executable path instead and
// name the process after its outermost .app bundle, which also folds helpers into their app.
static QString appName(qint64 pid, const QString &shortName)
{
    struct Entry { QString shortName, name; };
    static QHash<qint64, Entry> cache;
    auto it = cache.constFind(pid);
    if (it != cache.cend() && it->shortName == shortName) // same short name: pid not reused
        return it->name;
    if (cache.size() > 4096)
        cache.clear();

    QString name = shortName;
    char buf[PROC_PIDPATHINFO_MAXSIZE];
    if (pid > 0 && proc_pidpath(int(pid), buf, sizeof buf) > 0) {
        const QStringList parts = QString::fromUtf8(buf).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        static const QStringList bundles{QStringLiteral(".app"), QStringLiteral(".systemextension"),
                                         QStringLiteral(".appex"), QStringLiteral(".xpc")};
        auto bundleExt = [](const QString &p) -> qsizetype {
            for (const QString &e : bundles)
                if (p.endsWith(e))
                    return e.size();
            return 0;
        };
        auto app = std::find_if(parts.cbegin(), parts.cend(), [&](const QString &p) { return bundleExt(p) > 0; });
        if (app != parts.cend()) {
            name = app->chopped(bundleExt(*app));
            // Reverse-DNS bundle ids ("io.tailscale.ipn.macsys.network-extension") read as the vendor.
            const QStringList dns = name.split(QLatin1Char('.'));
            if (dns.size() >= 3 && dns[0].size() <= 3 && dns[0] == dns[0].toLower() && !dns[1].isEmpty())
                name = dns[1].front().toUpper() + dns[1].mid(1);
        } else if (!parts.isEmpty()) {
            // Versioned installs (".../claude/versions/2.1.346"): walk up to a meaningful directory.
            static const QSet<QString> skip{QStringLiteral("versions"), QStringLiteral("bin"), QStringLiteral("current"),
                                            QStringLiteral("libexec"), QStringLiteral("MacOS")};
            for (qsizetype i = parts.size() - 1; i >= 0; --i) {
                const QString &p = parts[i];
                if (p.isEmpty() || p.front().isDigit() || skip.contains(p))
                    continue;
                name = p;
                break;
            }
        }
    }
    cache.insert(pid, {shortName, name});
    return name;
}

QList<Connection> connections(bool *supported)
{
    *supported = true;
    // nettop reads the kernel's per-flow statistics for every process, no root needed, ~20 ms.
    // Process rows: "name.pid,,,bytes_in,bytes_out,"  Flow rows: "tcp4 a:p<->b:p,en0,Established,in,out,"
    const QByteArray out = run(QStringLiteral("/usr/bin/nettop"),
                               {QStringLiteral("-L"), QStringLiteral("1"), QStringLiteral("-x"), QStringLiteral("-n"),
                                QStringLiteral("-J"), QStringLiteral("interface,state,bytes_in,bytes_out")},
                               4000);
    QList<Connection> list;
    qint64 pid = -1;
    QString process;
    const QList<QByteArray> lines = out.split('\n');
    for (qsizetype li = 1; li < lines.size(); ++li) {
        const QByteArray &line = lines[li];
        if (line.isEmpty())
            continue;
        const QList<QByteArray> f = line.split(',');
        if (f.size() < 5)
            continue;
        const qsizetype n = f.size() - 1; // trailing empty field
        const QByteArray name = f.mid(0, n - 4).join(',');
        const bool isFlow = name.startsWith("tcp4 ") || name.startsWith("tcp6 ") || name.startsWith("udp4 ") || name.startsWith("udp6 ");
        if (!isFlow) {
            const int dot = name.lastIndexOf('.');
            pid = dot > 0 ? name.mid(dot + 1).toLongLong() : -1;
            process = appName(pid, QString::fromUtf8(dot > 0 ? name.left(dot) : name));
            continue;
        }
        const bool v6 = name.at(3) == '6';
        const QString ends = QString::fromUtf8(name.mid(5));
        const int arrow = ends.indexOf(QLatin1String("<->"));
        if (arrow < 0)
            continue;
        Connection c;
        c.proto = QString::fromLatin1(name.left(3)).toUpper() + (v6 ? QStringLiteral("6") : QString());
        splitEndpoint(ends.left(arrow), v6, &c.localAddr, &c.localPort);
        splitEndpoint(ends.mid(arrow + 3), v6, &c.remoteAddr, &c.remotePort);
        if (c.remotePort == 0)
            c.remoteAddr.clear();
        c.iface = QString::fromLatin1(f[n - 4]);
        c.state = QString::fromLatin1(f[n - 3]).toUpper();
        if (c.state.isEmpty() && c.remotePort)
            c.state = QStringLiteral("CONNECTED");
        c.rxBytes = f[n - 2].isEmpty() ? 0 : f[n - 2].toLongLong();
        c.txBytes = f[n - 1].isEmpty() ? 0 : f[n - 1].toLongLong();
        c.pid = pid;
        c.process = process;
        list.append(c);
    }
    return list;
}

QStringList processNames()
{
    const QByteArray out = run(QStringLiteral("/bin/ps"), {QStringLiteral("-axco"), QStringLiteral("comm=")});
    QSet<QString> seen;
    for (const QByteArray &line : out.split('\n')) {
        const QByteArray t = line.trimmed();
        if (!t.isEmpty())
            seen.insert(QString::fromUtf8(t).toLower());
    }
    return QStringList(seen.begin(), seen.end());
}

QHash<int, QString> interfaceHints()
{
    // "Hardware Port: Wi-Fi\nDevice: en0"
    const QByteArray out = run(QStringLiteral("/usr/sbin/networksetup"), {QStringLiteral("-listallhardwareports")});
    QHash<int, QString> hints;
    QString port;
    for (const QByteArray &raw : out.split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.startsWith("Hardware Port:")) {
            port = QString::fromUtf8(line.mid(14).trimmed());
        } else if (line.startsWith("Device:")) {
            const QByteArray dev = line.mid(7).trimmed();
            if (const unsigned idx = if_nametoindex(dev.constData()))
                hints.insert(int(idx), port);
        }
    }
    return hints;
}

} // namespace platform
