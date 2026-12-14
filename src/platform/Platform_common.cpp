#include "Platform.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

namespace platform {

QByteArray run(const QString &program, const QStringList &args, int timeoutMs)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
#if defined(Q_OS_UNIX)
    // vfork: a full fork() copies the page tables of this ~200 MB GUI process every time we
    // launch a tiny tool (nettop, ps, route...), which showed up as several % CPU in the kernel.
    p.setUnixProcessParameters(QProcess::UnixProcessFlag::UseVFork | QProcess::UnixProcessFlag::IgnoreSigPipe);
#endif
    p.start(program, args, QIODevice::ReadOnly);
    if (!p.waitForStarted(timeoutMs))
        return {};
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(500);
        return {};
    }
    return p.readAllStandardOutput();
}

QString tailscaleBinary()
{
    static const QString cached = [] {
        QString found = QStandardPaths::findExecutable(QStringLiteral("tailscale"));
        if (!found.isEmpty())
            return found;
        const QStringList candidates = {
#if defined(Q_OS_MACOS)
            // Opened from Finder the PATH is only /usr/bin:/bin:/usr/sbin:/sbin. The CLI shim the
            // Tailscale app installs first; the app binary itself works too, as a CLI only with
            // TAILSCALE_BE_CLI=1 (main.cpp sets it), otherwise it tries to start a second GUI.
            QStringLiteral("/usr/local/bin/tailscale"),
            QStringLiteral("/opt/homebrew/bin/tailscale"),
            QStringLiteral("/Applications/Tailscale.app/Contents/MacOS/Tailscale"),
#elif defined(Q_OS_WIN)
            QStringLiteral("C:/Program Files/Tailscale/tailscale.exe"),
#else
            QStringLiteral("/usr/bin/tailscale"),
            QStringLiteral("/usr/sbin/tailscale"),
#endif
        };
        for (const QString &c : candidates)
            if (QFileInfo(c).isExecutable())
                return c;
        return QString();
    }();
    return cached;
}

// ---------------------------------------------------------------- VPN clients

// A client's CLI: on PATH, or in the places its installer puts it. Cached per name.
static QString findTool(const QString &name, const QStringList &extra)
{
    static QHash<QString, QString> cache;
    const auto it = cache.constFind(name);
    if (it != cache.cend())
        return *it;
    QString found = QStandardPaths::findExecutable(name);
    if (found.isEmpty())
        found = QStandardPaths::findExecutable(name, {QStringLiteral("/usr/local/bin"), QStringLiteral("/opt/homebrew/bin"),
                                                      QStringLiteral("/usr/bin"), QStringLiteral("/usr/sbin")});
    for (const QString &c : extra)
        if (found.isEmpty() && QFileInfo(c).isExecutable())
            found = c;
    cache.insert(name, found);
    return found;
}

static QString text(const QString &tool, const QStringList &args)
{
    return tool.isEmpty() ? QString() : QString::fromUtf8(run(tool, args, 2500)).trimmed();
}

// "Key: value" lines -> lower-case key map
static QHash<QString, QString> keyValues(const QString &out)
{
    QHash<QString, QString> kv;
    for (const QString &line : out.split(QLatin1Char('\n'))) {
        const int c = line.indexOf(QLatin1Char(':'));
        if (c > 0)
            kv.insert(line.left(c).trimmed().toLower(), line.mid(c + 1).trimmed());
    }
    return kv;
}

static int connectedWord(const QString &s)
{
    const QString l = s.toLower();
    if (l.contains(QLatin1String("disconnected")) || l.contains(QLatin1String("not connected")))
        return 0;
    if (l.contains(QLatin1String("connected")))
        return 1;
    if (l.contains(QLatin1String("connecting")) || l.contains(QLatin1String("disconnecting")))
        return 0;
    return -1;
}

static ProviderStatus mullvad()
{
    ProviderStatus st{QStringLiteral("mullvad")};
    const QString out = text(findTool(QStringLiteral("mullvad"), {QStringLiteral("/Applications/Mullvad VPN.app/Contents/Resources/mullvad"),
                                                                  QStringLiteral("C:/Program Files/Mullvad VPN/resources/mullvad.exe")}),
                             {QStringLiteral("status"), QStringLiteral("-v")});
    if (out.isEmpty())
        return st;
    st.connected = connectedWord(out.section(QLatin1Char('\n'), 0, 0));
    const auto kv = keyValues(out);
    st.server = kv.value(QStringLiteral("relay"));
    QString loc = kv.value(QStringLiteral("visible location")); // "Sweden, Gothenburg. IPv4: 185.213.154.68"
    const int ipAt = loc.indexOf(QLatin1String(". IPv4:"));
    if (ipAt > 0) {
        st.endpoint = loc.mid(ipAt + 7).section(QLatin1Char(' '), 1, 1).trimmed();
        loc = loc.left(ipAt);
    }
    st.location = loc;
    // Older clients: "Connected to se-got-wg-001 (185.213.154.68:51820/UDP) in Gothenburg, Sweden"
    static const QRegularExpression old(QStringLiteral(R"(Connected to (\S+)(?: \(([^:)]+)[^)]*\))?(?: in (.+))?)"));
    const auto m = old.match(out);
    if (st.server.isEmpty() && m.hasMatch()) {
        st.server = m.captured(1);
        st.endpoint = m.captured(2);
        st.location = m.captured(3).trimmed();
    }
    return st;
}

static ProviderStatus warp()
{
    ProviderStatus st{QStringLiteral("warp")};
    const QString tool = findTool(QStringLiteral("warp-cli"), {QStringLiteral("/Applications/Cloudflare WARP.app/Contents/Resources/warp-cli"),
                                                               QStringLiteral("C:/Program Files/Cloudflare/Cloudflare WARP/warp-cli.exe")});
    const QString out = text(tool, {QStringLiteral("--accept-tos"), QStringLiteral("status")});
    if (!out.isEmpty())
        st.connected = connectedWord(keyValues(out).value(QStringLiteral("status update"), out));
    const QString mode = keyValues(text(tool, {QStringLiteral("--accept-tos"), QStringLiteral("settings")})).value(QStringLiteral("mode"));
    if (!mode.isEmpty())
        st.detail = QStringLiteral("Mode: ") + mode;
    return st;
}

static ProviderStatus nordvpn()
{
    ProviderStatus st{QStringLiteral("nordvpn")};
    const QString tool = findTool(QStringLiteral("nordvpn"), {});
    const auto kv = keyValues(text(tool, {QStringLiteral("status")}));
    if (kv.isEmpty())
        return st;
    st.connected = connectedWord(kv.value(QStringLiteral("status")));
    st.server = kv.value(QStringLiteral("hostname"), kv.value(QStringLiteral("server")));
    st.endpoint = kv.value(QStringLiteral("ip"));
    const QString city = kv.value(QStringLiteral("city")), country = kv.value(QStringLiteral("country"));
    st.location = city.isEmpty() ? country : country + QStringLiteral(", ") + city;
    if (keyValues(text(tool, {QStringLiteral("settings")})).value(QStringLiteral("meshnet")).toLower() == QLatin1String("enabled"))
        st.detail = QStringLiteral("Meshnet on");
    return st;
}

static ProviderStatus expressvpn()
{
    ProviderStatus st{QStringLiteral("expressvpn")};
    const QString ctl = findTool(QStringLiteral("expressvpnctl"), {QStringLiteral("/Applications/ExpressVPN.app/Contents/MacOS/expressvpnctl")});
    if (!ctl.isEmpty()) {
        st.connected = connectedWord(text(ctl, {QStringLiteral("get"), QStringLiteral("connectionstate")}));
        st.location = text(ctl, {QStringLiteral("get"), QStringLiteral("region")});
        return st;
    }
    const QString out = text(findTool(QStringLiteral("expressvpn"), {}), {QStringLiteral("status")});
    st.connected = out.isEmpty() ? -1 : connectedWord(out);
    if (out.startsWith(QLatin1String("Connected to ")))
        st.location = out.section(QLatin1Char('\n'), 0, 0).mid(13).trimmed();
    return st;
}

static ProviderStatus pia()
{
    ProviderStatus st{QStringLiteral("pia")};
    const QString tool = findTool(QStringLiteral("piactl"), {QStringLiteral("/Applications/Private Internet Access.app/Contents/MacOS/piactl"),
                                                             QStringLiteral("C:/Program Files/Private Internet Access/piactl.exe")});
    const QString state = text(tool, {QStringLiteral("get"), QStringLiteral("connectionstate")});
    if (state.isEmpty())
        return st;
    st.connected = connectedWord(state);
    st.location = text(tool, {QStringLiteral("get"), QStringLiteral("region")}).replace(QLatin1Char('-'), QLatin1Char(' '));
    st.endpoint = text(tool, {QStringLiteral("get"), QStringLiteral("vpnip")});
    if (st.endpoint == QLatin1String("Unknown"))
        st.endpoint.clear();
    return st;
}

static ProviderStatus proton()
{
    ProviderStatus st{QStringLiteral("proton")};
    const auto kv = keyValues(text(findTool(QStringLiteral("protonvpn-cli"), {}), {QStringLiteral("status")}));
    if (kv.isEmpty())
        return st;
    st.connected = kv.contains(QStringLiteral("server")) ? 1 : 0;
    st.server = kv.value(QStringLiteral("server"));
    st.endpoint = kv.value(QStringLiteral("ip"));
    st.location = kv.value(QStringLiteral("country"));
    return st;
}

static ProviderStatus netbird()
{
    ProviderStatus st{QStringLiteral("netbird")};
    const QJsonObject o = QJsonDocument::fromJson(run(findTool(QStringLiteral("netbird"), {QStringLiteral("C:/Program Files/Netbird/netbird.exe")}),
                                                      {QStringLiteral("status"), QStringLiteral("--json")}, 2500)).object();
    if (o.isEmpty())
        return st;
    const QJsonObject mgmt = o.value(QStringLiteral("management")).toObject();
    st.connected = mgmt.value(QStringLiteral("connected")).toBool() ? 1 : 0;
    st.server = QUrl(mgmt.value(QStringLiteral("url")).toString()).host();
    const QJsonObject peers = o.value(QStringLiteral("peers")).toObject();
    st.detail = QStringLiteral("%1 of %2 peers connected").arg(peers.value(QStringLiteral("connected")).toInt()).arg(peers.value(QStringLiteral("total")).toInt());
    return st;
}

static ProviderStatus zerotier()
{
    ProviderStatus st{QStringLiteral("zerotier")};
    const QString tool = findTool(QStringLiteral("zerotier-cli"), {QStringLiteral("/Library/Application Support/ZeroTier/One/zerotier-cli"),
                                                                   QStringLiteral("C:/ProgramData/ZeroTier/One/zerotier-one_x64.exe")});
    const QString info = text(tool, {QStringLiteral("info")}); // "200 info <node> 1.14.0 ONLINE" (needs the auth token)
    if (!info.startsWith(QLatin1String("200")))
        return st;
    st.connected = info.endsWith(QLatin1String("ONLINE")) ? 1 : 0;
    const QJsonArray nets = QJsonDocument::fromJson(run(tool, {QStringLiteral("-j"), QStringLiteral("listnetworks")}, 2500)).array();
    QStringList names;
    for (const QJsonValue v : nets)
        names.append(v.toObject().value(QStringLiteral("name")).toString());
    st.server = names.join(QStringLiteral(", "));
    st.detail = QStringLiteral("%1 network%2").arg(nets.size()).arg(nets.size() == 1 ? "" : "s");
    return st;
}

static ProviderStatus wireguard()
{
    ProviderStatus st{QStringLiteral("wireguard")};
    // Needs root on most systems; without it we only know the tunnel interface is up.
    const QString out = text(findTool(QStringLiteral("wg"), {}), {QStringLiteral("show"), QStringLiteral("all"), QStringLiteral("endpoints")});
    for (const QString &line : out.split(QLatin1Char('\n'))) {
        const QStringList f = line.split(QLatin1Char('\t'));
        if (f.size() >= 3 && f[2] != QLatin1String("(none)")) {
            const QString ep = f[2];
            st.endpoint = ep.startsWith(QLatin1Char('[')) ? ep.mid(1, ep.indexOf(QLatin1Char(']')) - 1) : ep.section(QLatin1Char(':'), 0, 0);
            st.server = f[0];
            st.connected = 1;
            break;
        }
    }
    return st;
}

static ProviderStatus cisco()
{
    ProviderStatus st{QStringLiteral("cisco")};
    const QString tool = findTool(QStringLiteral("vpn"), {QStringLiteral("/opt/cisco/secureclient/bin/vpn"), QStringLiteral("/opt/cisco/anyconnect/bin/vpn"),
                                                          QStringLiteral("C:/Program Files (x86)/Cisco/Cisco Secure Client/vpncli.exe"),
                                                          QStringLiteral("C:/Program Files (x86)/Cisco/Cisco AnyConnect Secure Mobility Client/vpncli.exe")});
    if (!tool.contains(QLatin1String("cisco"), Qt::CaseInsensitive))
        return st; // some other "vpn" on PATH
    const QString state = text(tool, {QStringLiteral("state")});
    if (state.isEmpty())
        return st;
    st.connected = connectedWord(state.section(QLatin1String("state:"), -1));
    const auto kv = keyValues(text(tool, {QStringLiteral("stats")}).replace(QLatin1String(">>"), QString()));
    st.endpoint = kv.value(QStringLiteral("server address"));
    st.server = kv.value(QStringLiteral("server"), st.endpoint);
    return st;
}

static ProviderStatus globalprotect()
{
    ProviderStatus st{QStringLiteral("globalprotect")};
    const auto kv = keyValues(text(findTool(QStringLiteral("globalprotect"), {}), {QStringLiteral("show"), QStringLiteral("--status")}));
    if (kv.isEmpty())
        return st;
    st.connected = connectedWord(kv.value(QStringLiteral("globalprotect status")));
    st.server = kv.value(QStringLiteral("gateway name"), kv.value(QStringLiteral("gateway")));
    return st;
}

QList<ProviderStatus> providerStatus(const QSet<QString> &running)
{
    using Probe = ProviderStatus (*)();
    static const QList<QPair<QString, Probe>> probes = {
        {QStringLiteral("mullvad"), mullvad}, {QStringLiteral("warp"), warp}, {QStringLiteral("nordvpn"), nordvpn},
        {QStringLiteral("expressvpn"), expressvpn}, {QStringLiteral("pia"), pia}, {QStringLiteral("proton"), proton},
        {QStringLiteral("netbird"), netbird}, {QStringLiteral("zerotier"), zerotier}, {QStringLiteral("wireguard"), wireguard},
        {QStringLiteral("cisco"), cisco}, {QStringLiteral("globalprotect"), globalprotect},
    };
    QList<ProviderStatus> out;
    for (const auto &p : probes)
        if (running.contains(p.first))
            out.append(p.second());
    return out;
}

} // namespace platform
