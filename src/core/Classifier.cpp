#include "Classifier.h"

#include <QHostAddress>
#include <QNetworkInterface>

const QList<ProviderDef> &providerDefs()
{
    static const QList<ProviderDef> defs = {
        {"tailscale", "Tailscale", {"tailscaled", "tailscale", "ipnextension"}, {"tailscale"}, {"tailscale"}},
        {"wireguard", "WireGuard", {"wireguard", "wireguard-go", "wg-quick"}, {"wg"}, {"wireguard"}},
        {"openvpn", "OpenVPN", {"openvpn", "tunnelblick", "openvpnconnect", "openvpn connect"}, {}, {"tap-windows", "openvpn", "ovpn"}},
        {"mullvad", "Mullvad VPN", {"mullvad-daemon", "mullvad vpn", "mullvad"}, {"wg-mullvad"}, {"mullvad"}},
        {"nordvpn", "NordVPN", {"nordvpnd", "nordvpn", "nordvpn-service"}, {"nordlynx", "nordtun"}, {"nordlynx", "nordvpn"}},
        {"proton", "Proton VPN", {"protonvpn", "proton vpn", "protonvpnservice"}, {"proton", "pvpn"}, {"proton"}},
        {"expressvpn", "ExpressVPN", {"expressvpnd", "expressvpn", "expressvpn.daemon"}, {}, {"expressvpn"}},
        {"surfshark", "Surfshark", {"surfshark"}, {}, {"surfshark"}},
        {"warp", "Cloudflare WARP", {"warp-svc", "cloudflare warp", "cloudflarewarp"}, {"cloudflarewarp"}, {"cloudflare warp", "cloudflarewarp"}},
        {"zerotier", "ZeroTier", {"zerotier-one", "zerotier"}, {"zt", "feth"}, {"zerotier"}},
        {"pia", "Private Internet Access", {"pia-daemon", "private internet access"}, {"wgpia"}, {"private internet access"}},
        {"cisco", "Cisco Secure Client (AnyConnect)", {"vpnagentd", "cisco secure client", "vpnui", "csc_ui"}, {"cscotun"}, {"anyconnect", "cisco"}},
        {"globalprotect", "GlobalProtect", {"pangps", "globalprotect", "pangpa"}, {"gpd"}, {"palo alto", "pangp"}},
        {"forti", "FortiClient", {"forticlient", "openfortivpn", "fortitray"}, {}, {"fortinet"}},
        {"netbird", "NetBird", {"netbird"}, {"wt0", "nb"}, {"netbird"}},
        {"zscaler", "Zscaler", {"zscaler", "zsatunnel", "zstunnel", "zsaservice", "zsatray"}, {}, {"zscaler"}},
    };
    return defs;
}

static bool startsWithAny(const QString &s, const QStringList &prefixes)
{
    for (const QString &p : prefixes)
        if (s.startsWith(p))
            return true;
    return false;
}

static bool containsAny(const QString &s, const QStringList &words)
{
    for (const QString &w : words)
        if (s.contains(w))
            return true;
    return false;
}

static bool isTailscaleAddr(const QHostAddress &a)
{
    return a.isInSubnet(QHostAddress(QStringLiteral("100.64.0.0")), 10)
        || a.isInSubnet(QHostAddress(QStringLiteral("fd7a:115c:a1e0::")), 48);
}

IfaceClass classifyInterface(const IfaceInfo &f)
{
    const QString name = f.name.toLower();
    const QString human = f.human.toLower();
    const QString hint = f.hint.toLower();
    const auto type = QNetworkInterface::InterfaceType(f.type);

    if (type == QNetworkInterface::Loopback)
        return {QStringLiteral("loopback"), {}};

    for (const QString &a : f.addrs)
        if (isTailscaleAddr(QHostAddress(a)))
            return {QStringLiteral("tailscale"), QStringLiteral("tailscale")};

    // Most specific prefixes first (wg-mullvad before wg).
    const ProviderDef *best = nullptr;
    int bestLen = 0;
    for (const ProviderDef &p : providerDefs()) {
        for (const QString &pre : p.ifPrefixes)
            if ((name.startsWith(pre) || human.startsWith(pre)) && pre.size() > bestLen) {
                best = &p;
                bestLen = int(pre.size());
            }
        if (!best && (containsAny(hint, p.hintWords) || containsAny(human, p.hintWords)))
            best = &p;
    }
    if (best)
        return {best->id == QLatin1String("tailscale") ? QStringLiteral("tailscale") : QStringLiteral("vpn"), best->id};

    const bool tunnelName = startsWithAny(name, {"utun", "tun", "tap", "ppp", "ipsec", "gif", "stf"});
    const bool tunnelHint = containsAny(hint, {"tunnel", "wintun", "vpn", "virtual private"});
    if (tunnelName || tunnelHint || type == QNetworkInterface::Ppp) {
        // macOS keeps utun0..3 for iCloud / Continuity with only link-local addresses.
        if (!f.routable)
            return {QStringLiteral("system"), {}};
        return {QStringLiteral("vpn"), {}};
    }

    if (startsWithAny(name, {"awdl", "llw", "anpi", "ap1", "bridge", "vmenet", "docker", "veth", "virbr", "vboxnet", "vmnet"}))
        return {QStringLiteral("system"), {}};
    if (!f.routable)
        return {QStringLiteral("system"), {}};

    if (type == QNetworkInterface::Wifi || hint.contains(QLatin1String("wi-fi")) || hint.contains(QLatin1String("wireless")) || hint.contains(QLatin1String("airport")))
        return {QStringLiteral("wifi"), {}};
    if (type == QNetworkInterface::Phonet || name.startsWith(QLatin1String("rmnet")) || name.startsWith(QLatin1String("pdp_ip")) || name.startsWith(QLatin1String("ccmni")))
        return {QStringLiteral("cellular"), {}};
    if (type == QNetworkInterface::Ethernet || hint.contains(QLatin1String("ethernet")) || hint.contains(QLatin1String("thunderbolt")) || hint.contains(QLatin1String("usb")))
        return {QStringLiteral("ethernet"), {}};
    return {QStringLiteral("other"), {}};
}

QString addressScope(const QString &addr)
{
    if (addr.isEmpty())
        return QStringLiteral("listen");
    const QHostAddress a(addr);
    if (a.isLoopback())
        return QStringLiteral("loopback");
    if (isTailscaleAddr(a))
        return QStringLiteral("tailscale");
    if (a.isMulticast() || a.isBroadcast())
        return QStringLiteral("multicast");
    if (a.isPrivateUse() || a.isLinkLocal() || a.isUniqueLocalUnicast() || a.isSiteLocal())
        return QStringLiteral("lan");
    return QStringLiteral("internet");
}

QString resolverName(const QString &addr)
{
    static const QHash<QString, QString> known = {
        {"1.1.1.1", "Cloudflare"}, {"1.0.0.1", "Cloudflare"}, {"2606:4700:4700::1111", "Cloudflare"}, {"2606:4700:4700::1001", "Cloudflare"},
        {"1.1.1.2", "Cloudflare (malware)"}, {"1.1.1.3", "Cloudflare (family)"},
        {"8.8.8.8", "Google"}, {"8.8.4.4", "Google"}, {"2001:4860:4860::8888", "Google"}, {"2001:4860:4860::8844", "Google"},
        {"9.9.9.9", "Quad9"}, {"149.112.112.112", "Quad9"}, {"2620:fe::fe", "Quad9"},
        {"208.67.222.222", "OpenDNS"}, {"208.67.220.220", "OpenDNS"},
        {"94.140.14.14", "AdGuard"}, {"94.140.15.15", "AdGuard"},
        {"76.76.2.0", "Control D"}, {"45.90.28.0", "NextDNS"}, {"45.90.30.0", "NextDNS"},
        {"100.100.100.100", "Tailscale MagicDNS"}, {"fd7a:115c:a1e0::53", "Tailscale MagicDNS"},
        {"10.64.0.1", "Mullvad"}, {"194.242.2.2", "Mullvad"},
        {"103.86.96.100", "NordVPN"}, {"103.86.99.100", "NordVPN"},
        {"10.2.0.1", "Proton VPN"}, {"127.0.0.53", "systemd-resolved"},
    };
    const auto it = known.constFind(addr);
    if (it != known.cend())
        return *it;
    const QHostAddress a(addr);
    if (a.isLoopback())
        return QStringLiteral("Local resolver");
    if (a.isPrivateUse() || a.isLinkLocal() || a.isUniqueLocalUnicast())
        return QStringLiteral("Router / LAN");
    return QStringLiteral("Public resolver");
}

bool isPhysicalKind(const QString &k)
{
    return k == QLatin1String("wifi") || k == QLatin1String("ethernet") || k == QLatin1String("cellular") || k == QLatin1String("other");
}

bool isTunnelKind(const QString &k)
{
    return k == QLatin1String("vpn") || k == QLatin1String("tailscale");
}
