#include "Monitor.h"

#include "RowModel.h"
#include "Sampler.h"
#include "SortFilterModel.h"
#include "geo/GeoDb.h"
#include "geo/WorldData.h"

#include <QPointF>

#include <array>

#include <QHostInfo>
#include <QJsonArray>
#include <cmath>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QSettings>
#include <QStyleHints>
#include <QSysInfo>

static constexpr int kIfHistory = 60;
static constexpr int kTotalHistory = 120;
static constexpr int kMaxHostCache = 5000;
static constexpr int kMaxHostInflight = 8;

static QString orgName(QString org);
static const QHash<QString, QPointF> &countryPoints();
static QString countryName(const QString &iso);

static void pushHistory(QList<qreal> &h, qreal v, int cap)
{
    if (h.size() >= cap)
        h.removeFirst();
    h.append(v);
}

static QVariantList toVariant(const QList<qreal> &l)
{
    QVariantList v;
    v.reserve(l.size());
    for (qreal x : l)
        v.append(x);
    return v;
}

Monitor::Monitor(QObject *parent)
    : QObject(parent)
    , m_ifModel(new RowModel({"key", "name", "label", "hint", "kind", "provider", "addresses", "isRoute",
                              "rxRate", "txRate", "rxTotal", "txTotal", "rxHistory", "txHistory"}, this))
    , m_providerModel(new RowModel({"key", "name", "running", "tunnelUp", "routing", "detail", "connected", "server", "location",
                                    "flag", "icon"}, this))
    , m_connModel(new RowModel({"key", "process", "pid", "proto", "local", "remote", "port", "host", "state",
                                "scope", "via", "country"}, this))
    , m_peerModel(new RowModel({"key", "name", "dnsName", "os", "ip", "online", "connection", "isExitNode",
                                "exitNodeOption", "rx", "tx", "sortKey"}, this))
    , m_connProxy(new SortFilterModel(m_connModel, {"process", "remote", "host", "proto", "state", "via"}, this))
    , m_peerProxy(new SortFilterModel(m_peerModel, {"name", "ip", "os", "connection"}, this))
    , m_geo(new GeoDb(QStringLiteral("country"), {"country", "iso_code"}, this))
    , m_asn(new GeoDb(QStringLiteral("asn"), {"autonomous_system_organization"}, this))
    , m_appModel(new RowModel({"key", "name", "rxRate", "txRate", "rate", "rxTotal", "txTotal", "connections", "topDest",
                               "history", "rank"}, this))
    , m_appProxy(new SortFilterModel(m_appModel, {"name", "topDest"}, this))
    , m_graphModel(new RowModel({"key", "col", "label", "sub", "rate", "conns", "flag"}, this))
    , m_countryModel(new RowModel({"key", "name", "flag", "lat", "lon", "rate", "conns", "rank"}, this))
    , m_countryProxy(new SortFilterModel(m_countryModel, {"name", "key"}, this))
    , m_bypassModel(new RowModel({"key", "app", "conns", "rate", "dest", "via", "since"}, this))
    , m_history(new History(this))
    , m_leak(new LeakTest([this] { return leakContext(); }, [this](const QString &ip) { return m_geo->lookup(ip); },
                          [this](const QString &ip) { const QString o = m_asn->lookup(ip); return o.isEmpty() ? o : orgName(o); }, this))
    , m_fleet(new Fleet([this] { return snapshot(); }, this))
{
    qRegisterMetaType<NetSample>();
    qRegisterMetaType<QList<Connection>>();
    qRegisterMetaType<QList<ProviderStatus>>();

    m_connProxy->setHideLocal(true);
    m_connProxy->setSortBy(QStringLiteral("process"));
    m_peerProxy->setSortBy(QStringLiteral("sortKey"));
    m_appProxy->setSortBy(QStringLiteral("rank"));
    m_appProxy->setDescending(true);
    m_countryProxy->setSortBy(QStringLiteral("rank"));
    m_countryProxy->setDescending(true);
    m_clock.start();
    connect(m_geo, &GeoDb::stateChanged, this, &Monitor::geoStateChanged);

    m_tunnel = {{"active", false}, {"label", tr("None")}, {"detail", tr("Detecting…")}};
    m_egress = {{"loading", false}};
    m_tailscale = {{"available", false}};

    m_sampler = new Sampler;
    m_sampler->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_sampler, &QObject::deleteLater);
    connect(m_sampler, &Sampler::sampled, this, &Monitor::onSample);
    connect(m_sampler, &Sampler::connectionsSampled, this, &Monitor::onConnections);
    connect(m_sampler, &Sampler::tailscaleSampled, this, &Monitor::onTailscale);
    connect(m_sampler, &Sampler::providersSampled, this, &Monitor::onProviders);
    m_thread.setObjectName(QStringLiteral("sampler"));
    m_thread.start(QThread::LowPriority);
    QMetaObject::invokeMethod(m_sampler, &Sampler::start, Qt::QueuedConnection);

    m_egressDebounce.setSingleShot(true);
    m_egressDebounce.setInterval(1500);
    connect(&m_egressDebounce, &QTimer::timeout, this, &Monitor::refreshEgress);

    // Recording and sharing keep a slow background sampler alive while the window is hidden.
    connect(m_history, &History::recordingChanged, this, &Monitor::applySamplerMode);
    connect(m_fleet, &Fleet::sharingChanged, this, &Monitor::applySamplerMode);
    connect(m_leak, &LeakTest::finished, this, [this](const QString &verdict, const QString &summary) {
        m_history->addEvent(QStringLiteral("leak-") + verdict, tr("Leak test"), summary);
    });
    m_geo->ensure(); // destinations are recorded from the start
    m_asn->ensure();

    m_appearance = QSettings().value(QStringLiteral("appearance"), 0).toInt();
    if (qGuiApp) {
        const QStringList args = QCoreApplication::arguments(); // --light / --dark: one-off override for screenshots
        if (args.contains(QStringLiteral("--light")))
            m_appearance = 1;
        else if (args.contains(QStringLiteral("--dark")))
            m_appearance = 2;
        if (m_appearance == 1)
            QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Light);
        else if (m_appearance == 2)
            QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
    }
    applySamplerMode();
}

void Monitor::setAppearance(int a)
{
    a = std::clamp(a, 0, 2);
    if (a == m_appearance)
        return;
    m_appearance = a;
    QSettings().setValue(QStringLiteral("appearance"), a);
    if (qGuiApp) {
        if (a == 0)
            QGuiApplication::styleHints()->unsetColorScheme();
        else
            QGuiApplication::styleHints()->setColorScheme(a == 1 ? Qt::ColorScheme::Light : Qt::ColorScheme::Dark);
    }
    emit appearanceChanged();
}

void Monitor::applySamplerMode()
{
    const bool fg = m_active;
    const bool bg = m_history->recording() || m_fleet->sharing();
    // Flows feed the traffic pages, history, and the bypass alert while a VPN carries traffic.
    const bool conns = m_connEnabled || m_history->recording() || m_tunnel.value(QStringLiteral("active")).toBool();
    QMetaObject::invokeMethod(m_sampler, [s = m_sampler, fg, bg, conns] {
        s->setConnectionsEnabled(conns);
        s->setMode(fg, bg);
    }, Qt::QueuedConnection);
}

Monitor::~Monitor()
{
    m_thread.quit();
    m_thread.wait();
}

void Monitor::setActive(bool a)
{
    if (a == m_active)
        return;
    m_active = a;
    applySamplerMode();
    emit activeChanged();
}

void Monitor::setConnectionsEnabled(bool e)
{
    if (e == m_connEnabled)
        return;
    m_connEnabled = e;
    applySamplerMode();
    emit connectionsEnabledChanged();
}

QString Monitor::hostName() const { return QSysInfo::machineHostName(); }
QString Monitor::platformName() const { return QSysInfo::prettyProductName(); }

QString Monitor::providerName(const QString &id) const
{
    for (const ProviderDef &p : providerDefs())
        if (p.id == id)
            return p.name;
    return {};
}

// ---------------------------------------------------------------- interfaces & rates

void Monitor::onSample(const NetSample &s)
{
    if (s.slow) {
        QHash<int, IfState> next;
        next.reserve(s.ifaces.size());
        for (const IfaceInfo &f : s.ifaces) {
            IfState st = m_if.value(f.index);
            st.info = f;
            st.cls = classifyInterface(f);
            next.insert(f.index, std::move(st));
        }
        m_if = std::move(next);
        m_processes = s.processes;

        // Unnamed tunnel + exactly one VPN app running: that app owns it.
        QStringList runningVpns;
        for (const ProviderDef &p : providerDefs()) {
            if (p.id == QLatin1String("tailscale"))
                continue;
            for (const QString &proc : m_processes)
                if (std::any_of(p.processes.cbegin(), p.processes.cend(), [&](const QString &n) { return proc.startsWith(n); })) {
                    runningVpns.append(p.id);
                    break;
                }
        }
        if (runningVpns.size() == 1)
            for (IfState &st : m_if)
                if (st.cls.kind == QLatin1String("vpn") && st.cls.provider.isEmpty() && st.info.up)
                    st.cls.provider = runningVpns.first();

        if (s.dns != m_dnsRaw) {
            m_dnsRaw = s.dns;
            m_dns.clear();
            for (const DnsServer &d : s.dns)
                m_dns.append(QVariantMap{{"server", d.server}, {"scope", d.scope}, {"name", resolverName(d.server)}});
            emit dnsChanged();
        }
        m_routeIndex = s.routeIndex;
    }

    updateInterfaces(s);
    if (s.slow) {
        updateRoute();
        updateProviders();
    }
}

void Monitor::updateInterfaces(const NetSample &s)
{
    double rx = 0, tx = 0, trx = 0, ttx = 0;
    QList<RowModel::Row> rows;
    for (auto it = m_if.begin(); it != m_if.end(); ++it) {
        IfState &st = it.value();
        const auto c = s.counters.constFind(it.key());
        if (c != s.counters.cend()) {
            if (st.at >= 0 && s.msecs > st.at) {
                const double dt = (s.msecs - st.at) / 1000.0;
                st.rxRate = c->rx >= st.rx ? (c->rx - st.rx) / dt : 0; // counter reset -> 0
                st.txRate = c->tx >= st.tx ? (c->tx - st.tx) / dt : 0;
            }
            st.rx = c->rx;
            st.tx = c->tx;
            st.at = s.msecs;
        }
        pushHistory(st.rxHist, st.rxRate, kIfHistory);
        pushHistory(st.txHist, st.txRate, kIfHistory);

        const QString &kind = st.cls.kind;
        if (!st.info.up || kind == QLatin1String("system") || kind == QLatin1String("loopback"))
            continue;
        if (isPhysicalKind(kind)) {
            rx += st.rxRate;
            tx += st.txRate;
        } else if (isTunnelKind(kind)) {
            trx += st.rxRate;
            ttx += st.txRate;
        }
        const QString label = !st.info.hint.isEmpty() && st.info.human == st.info.name ? st.info.hint : st.info.human;
        rows.append({QString::number(it.key()), st.info.name, label, st.info.hint, kind,
                     providerName(st.cls.provider), st.info.addrs.join(QStringLiteral(", ")),
                     it.key() == m_routeIndex, st.rxRate, st.txRate, st.rx, st.tx,
                     toVariant(st.rxHist), toVariant(st.txHist)});
    }
    // Route first, then physical, then tunnels; stable by name.
    std::sort(rows.begin(), rows.end(), [](const RowModel::Row &a, const RowModel::Row &b) {
        auto rank = [](const RowModel::Row &r) {
            if (r[7].toBool()) return 0;
            const QString k = r[4].toString();
            return isPhysicalKind(k) ? 1 : isTunnelKind(k) ? 2 : 3;
        };
        const int ra = rank(a), rb = rank(b);
        return ra != rb ? ra < rb : a[1].toString() < b[1].toString();
    });
    m_ifModel->apply(rows);

    if (m_lastSampleMs >= 0 && s.msecs > m_lastSampleMs) {
        const double dt = (s.msecs - m_lastSampleMs) / 1000.0;
        m_history->addTraffic(rx * dt, tx * dt, (trx + ttx) * dt);
    }
    m_lastSampleMs = s.msecs;
    m_rx = rx;
    m_tx = tx;
    m_tunRx = trx;
    m_tunTx = ttx;
    pushHistory(m_rxHist, rx, kTotalHistory);
    pushHistory(m_txHist, tx, kTotalHistory);
    emit ratesChanged();
}

void Monitor::updateRoute()
{
    const auto route = m_if.constFind(m_routeIndex);
    const bool haveRoute = route != m_if.cend();
    const QString routeKind = haveRoute ? route->cls.kind : QString();

    // Physical link: the route itself, or (under a full tunnel) the busiest physical interface.
    const IfState *link = nullptr;
    if (haveRoute && isPhysicalKind(routeKind)) {
        link = &*route;
    } else {
        for (const IfState &st : m_if)
            if (st.info.up && st.info.routable && isPhysicalKind(st.cls.kind) && (!link || st.rx > link->rx))
                link = &st;
    }
    QVariantMap linkMap;
    if (link) {
        const QString label = !link->info.hint.isEmpty() ? link->info.hint : link->info.human;
        linkMap = {{"label", label}, {"kind", link->cls.kind},
                   {"detail", link->info.name + (link->info.addrs.isEmpty() ? QString() : QStringLiteral(" · ") + link->info.addrs.first())}};
    } else {
        linkMap = {{"label", tr("Offline")}, {"kind", QString()}, {"detail", tr("No active network")}};
    }

    QVariantMap tun;
    const QString exitNode = m_tailscale.value(QStringLiteral("exitNode")).toString();
    if (haveRoute && isTunnelKind(routeKind)) {
        const QString name = providerName(route->cls.provider);
        QString detail = tr("All internet traffic · %1").arg(route->info.name);
        if (route->cls.provider == QLatin1String("tailscale") && !exitNode.isEmpty())
            detail = tr("Exit node %1 · %2").arg(exitNode, route->info.name);
        tun = {{"active", true}, {"label", name.isEmpty() ? tr("VPN") : name}, {"detail", detail}};
    } else {
        QStringList split;
        for (const IfState &st : m_if)
            if (st.info.up && isTunnelKind(st.cls.kind)) {
                const QString n = providerName(st.cls.provider);
                split.append(n.isEmpty() ? st.info.name : n);
            }
        split.removeDuplicates();
        if (split.isEmpty())
            tun = {{"active", false}, {"label", tr("None")}, {"detail", tr("Traffic goes direct")}};
        else
            tun = {{"active", false}, {"label", split.join(QStringLiteral(", "))}, {"detail", tr("Split tunnel · internet goes direct")}};
    }

    if (linkMap != m_link || tun != m_tunnel) {
        const bool wasActive = m_tunnel.value(QStringLiteral("active")).toBool();
        const QString wasLink = m_link.value(QStringLiteral("label")).toString();
        const bool first = m_link.isEmpty();
        m_link = linkMap;
        m_tunnel = tun;
        emit routeChanged();
        const bool active = tun.value(QStringLiteral("active")).toBool();
        if (!first && active != wasActive)
            m_history->addEvent(active ? QStringLiteral("vpn-on") : QStringLiteral("vpn-off"),
                                active ? tr("%1 connected").arg(tun.value(QStringLiteral("label")).toString()) : tr("VPN off"),
                                active ? tun.value(QStringLiteral("detail")).toString() : tr("Traffic goes direct"));
        const QString nowLink = linkMap.value(QStringLiteral("label")).toString();
        if (!first && nowLink != wasLink)
            m_history->addEvent(QStringLiteral("network"), tr("Network: %1").arg(nowLink), linkMap.value(QStringLiteral("detail")).toString());
        if (active != wasActive) {
            m_bypassSince.clear();
            applySamplerMode();
        }
    }

    // Exit path changed (VPN on/off, network switch): re-check the public IP shortly after.
    const QString sig = QString::number(m_routeIndex) + routeKind + linkMap.value("detail").toString();
    if (sig != m_routeSignature) {
        m_routeSignature = sig;
        m_egressDebounce.start();
    }
}

void Monitor::updateProviders()
{
    QList<RowModel::Row> rows;
    const QString exitNode = m_tailscale.value(QStringLiteral("exitNode")).toString();
    const QString egressIso = m_egress.value(QStringLiteral("countryCode")).toString();
    const QString egressCountry = m_egress.value(QStringLiteral("country")).toString();
    for (const ProviderDef &p : providerDefs()) {
        const bool running = std::any_of(m_processes.cbegin(), m_processes.cend(), [&](const QString &proc) {
            return std::any_of(p.processes.cbegin(), p.processes.cend(), [&](const QString &n) { return proc.startsWith(n); });
        });
        QStringList ifs;
        bool routing = false;
        for (auto it = m_if.cbegin(); it != m_if.cend(); ++it)
            if (it->cls.provider == p.id && it->info.up && it->info.routable) {
                ifs.append(it->info.name);
                routing = routing || it.key() == m_routeIndex;
            }
        const ProviderStatus st = m_providerStatus.value(p.id);
        int connected = st.connected;
        QString server = st.server, location = st.location, detail = st.detail;
        if (p.id == QLatin1String("warp")) {
            const QString w = m_egress.value(QStringLiteral("warp")).toString();
            if (!w.isEmpty() && w != QLatin1String("off")) {
                connected = 1;
                server = tr("Cloudflare %1").arg(m_egress.value(QStringLiteral("colo")).toString());
            }
        } else if (p.id == QLatin1String("tailscale") && m_tailscale.value(QStringLiteral("available")).toBool()) {
            connected = m_tailscale.value(QStringLiteral("running")).toBool() ? 1 : 0;
            server = exitNode.isEmpty() ? m_tailscale.value(QStringLiteral("tailnet")).toString() : tr("Exit node %1").arg(exitNode);
        }
        if (!running && ifs.isEmpty() && connected != 1)
            continue;

        // Where traffic comes out: the measured exit when this provider carries the default route,
        // otherwise what the client reports, otherwise where its server is.
        QString iso;
        if (routing && !egressIso.isEmpty()) {
            iso = egressIso;
            location = egressCountry;
        } else if (!location.isEmpty()) {
            iso = isoForLocation(location);
        } else if (!st.endpoint.isEmpty()) {
            iso = m_geo->lookup(st.endpoint);
            if (!iso.isEmpty())
                location = tr("Server in %1").arg(countryName(iso));
        }
        if (detail.isEmpty()) {
            if (routing)
                detail = p.id == QLatin1String("tailscale") && !exitNode.isEmpty() ? tr("Exit node %1").arg(exitNode) : tr("Carries all internet traffic");
            else if (!ifs.isEmpty())
                detail = tr("Tunnel up on %1").arg(ifs.join(QStringLiteral(", ")));
            else if (connected == 0)
                detail = tr("Not connected");
            else
                detail = tr("App running, no tunnel");
        }
        rows.append({p.id, p.name, running, !ifs.isEmpty(), routing, detail, connected, server, location,
                     iso, p.id});
    }
    for (auto it = m_if.cbegin(); it != m_if.cend(); ++it)
        if (it->cls.kind == QLatin1String("vpn") && it->cls.provider.isEmpty() && it->info.up) {
            const bool routing = it.key() == m_routeIndex;
            rows.append({QStringLiteral("unknown:") + it->info.name, tr("Unknown VPN (%1)").arg(it->info.name), false, true, routing,
                         it->info.addrs.join(QStringLiteral(", ")), 1, QString(),
                         routing ? egressCountry : QString(), routing ? egressIso : QString(), QString()});
        }
    m_providerModel->apply(rows);
}

void Monitor::onProviders(const QList<ProviderStatus> &list)
{
    QHash<QString, ProviderStatus> next;
    for (const ProviderStatus &st : list)
        next.insert(st.id, st);
    if (next == m_providerStatus)
        return;
    m_providerStatus = next;
    updateProviders();
}

QStringList Monitor::supportedProviders() const
{
    QStringList names;
    for (const ProviderDef &p : providerDefs())
        names.append(p.name);
    return names;
}

// "Sweden, Gothenburg" / "USA - New York" / "us new york" -> ISO code, best effort
QString Monitor::isoForLocation(const QString &location) const
{
    static const QHash<QString, QString> byName = [] {
        QHash<QString, QString> h;
        for (int i = 0; i < world::kCountryCount; ++i) {
            const QString iso = QString::fromLatin1(world::kCountries[i].iso);
            const auto t = QLocale::codeToTerritory(iso);
            if (t != QLocale::AnyTerritory)
                h.insert(QLocale::territoryToString(t).toLower(), iso);
        }
        h.insert(QStringLiteral("usa"), QStringLiteral("US"));
        h.insert(QStringLiteral("uk"), QStringLiteral("GB"));
        h.insert(QStringLiteral("united kingdom"), QStringLiteral("GB"));
        return h;
    }();
    const QString l = location.toLower();
    for (const QString &part : l.split(QRegularExpression(QStringLiteral("\\s*[,\\-]\\s*")), Qt::SkipEmptyParts)) {
        const auto it = byName.constFind(part.trimmed());
        if (it != byName.cend())
            return *it;
    }
    const QString first = l.section(QLatin1Char(' '), 0, 0);
    if (first.size() == 2 && countryPoints().contains(first.toUpper()))
        return first.toUpper(); // PIA regions: "us new york"
    return {};
}

// ---------------------------------------------------------------- public IP

void Monitor::refreshEgress()
{
    if (!m_net) {
        m_net = new QNetworkAccessManager(this);
        m_net->setTransferTimeout(8000);
    }
    m_egress.insert(QStringLiteral("loading"), true);
    emit egressChanged();

    // Cloudflare's trace endpoint: no key, tells the exit IP, country, edge and WARP state.
    QNetworkRequest req(QUrl(QStringLiteral("https://www.cloudflare.com/cdn-cgi/trace")));
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    QNetworkReply *reply = m_net->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        QVariantMap e;
        if (reply->error() != QNetworkReply::NoError) {
            e = {{"error", reply->errorString()}};
        } else {
            QHash<QString, QString> kv;
            for (const QByteArray &line : reply->readAll().split('\n')) {
                const int eq = line.indexOf('=');
                if (eq > 0)
                    kv.insert(QString::fromUtf8(line.left(eq)), QString::fromUtf8(line.mid(eq + 1)));
            }
            const QString code = kv.value(QStringLiteral("loc"));
            const auto territory = QLocale::codeToTerritory(code);
            e = {{"ip", kv.value(QStringLiteral("ip"))},
                 {"countryCode", code},
                 {"country", territory == QLocale::AnyTerritory ? code : QLocale::territoryToString(territory)},
                 {"colo", kv.value(QStringLiteral("colo"))},
                 {"warp", kv.value(QStringLiteral("warp"))}};
        }
        e.insert(QStringLiteral("loading"), false);
        const QString oldIp = m_egress.value(QStringLiteral("ip")).toString(), newIp = e.value(QStringLiteral("ip")).toString();
        if (!oldIp.isEmpty() && !newIp.isEmpty() && oldIp != newIp)
            m_history->addEvent(QStringLiteral("ip"), tr("Public IP is now %1").arg(newIp), e.value(QStringLiteral("country")).toString());
        m_egress = e;
        emit egressChanged();
        updateProviders(); // exit country of the routing provider
    });
}

// ---------------------------------------------------------------- connections

QString Monitor::routeVia() const
{
    if (m_tunnel.value(QStringLiteral("active")).toBool())
        return m_tunnel.value(QStringLiteral("label")).toString();
    return m_link.value(QStringLiteral("label")).toString();
}

void Monitor::onConnections(const QList<Connection> &list, bool supported)
{
    if (supported != m_connSupported) {
        m_connSupported = supported;
        emit connectionsSupportedChanged();
    }
    QList<RowModel::Row> rows;
    rows.reserve(list.size());
    QSet<QString> seen;
    seen.reserve(list.size());
    for (const Connection &c : list) {
        const QString key = c.proto + QLatin1Char('|') + c.localAddr + QLatin1Char('|') + QString::number(c.localPort) + QLatin1Char('|')
            + c.remoteAddr + QLatin1Char('|') + QString::number(c.remotePort) + QLatin1Char('|') + QString::number(c.pid);
        if (seen.contains(key))
            continue; // the same socket shared by several fds
        seen.insert(key);
        const QString scope = addressScope(c.remoteAddr);
        QString host, iso;
        if (scope == QLatin1String("internet")) {
            const auto h = m_hosts.constFind(c.remoteAddr);
            if (h != m_hosts.cend())
                host = *h;
            else
                resolveHost(c.remoteAddr);
            iso = m_geo->lookup(c.remoteAddr);
        }
        const QString rowVia = scope == QLatin1String("listen") ? QString() : flowRoute(c, scope);
        const QString local = (c.localAddr.isEmpty() ? QStringLiteral("*") : c.localAddr) + QLatin1Char(':') + QString::number(c.localPort);
        rows.append({key, c.process.isEmpty() ? tr("(pid %1)").arg(c.pid) : c.process, c.pid, c.proto, local,
                     c.remoteAddr, c.remotePort ? QVariant(c.remotePort) : QVariant(QString()), host,
                     c.state.isEmpty() && scope == QLatin1String("listen") ? QStringLiteral("LISTEN") : c.state, scope, rowVia,
                     iso});
    }
    m_connModel->apply(rows);
    updateFlows(list, m_clock.elapsed());
}

QString Monitor::flowRoute(const Connection &c, const QString &scope) const
{
    if (scope == QLatin1String("loopback"))
        return tr("This device");
    if (!c.iface.isEmpty()) { // macOS reports the interface of every flow
        for (const IfState &st : m_if) {
            if (st.info.name != c.iface)
                continue;
            if (isTunnelKind(st.cls.kind)) {
                const QString n = providerName(st.cls.provider);
                return n.isEmpty() ? tr("VPN") : n;
            }
            if (st.cls.kind == QLatin1String("loopback"))
                return tr("This device");
            return st.info.hint.isEmpty() ? st.info.human : st.info.hint;
        }
        return c.iface;
    }
    if (scope == QLatin1String("tailscale"))
        return QStringLiteral("Tailscale");
    if (scope == QLatin1String("lan"))
        return m_link.value(QStringLiteral("label")).toString();
    return routeVia();
}

static QString plural(int n, const QString &one, const QString &many)
{
    return QString::number(n) + QLatin1Char(' ') + (n == 1 ? one : many);
}

// "Cloudflare, Inc." -> "Cloudflare", "GOOGLE" -> "Google", "Amazon.com, Inc." -> "Amazon"
static QString orgName(QString org)
{
    static const QStringList suffixes = {", Inc.", " Inc.", ", LLC", " LLC", " Ltd.", " Ltd", " Limited", " Corporation",
                                         " Corp.", " GmbH", " B.V.", " S.A.", ".com", " Co."};
    for (bool again = true; again;) {
        again = false;
        for (const QString &s : suffixes)
            if (org.endsWith(s, Qt::CaseInsensitive)) {
                org.chop(s.size());
                again = true;
            }
    }
    org = org.trimmed();
    if (org.size() > 3 && org == org.toUpper()) { // all-caps registry names: "DISH MEDIA" -> "Dish Media"
        QStringList words = org.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        for (QString &w : words)
            if (w.size() > 3 || words.size() == 1)
                w = w.left(1) + w.mid(1).toLower();
        org = words.join(QLatin1Char(' '));
    }
    return org;
}

static QString registrableDomain(const QString &host)
{
    const QStringList l = host.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    if (l.size() <= 2)
        return host;
    static const QSet<QString> generic = {"co", "com", "net", "org", "ac", "gov", "edu", "ne", "or"};
    const bool cc = l.last().size() == 2 && generic.contains(l[l.size() - 2]);
    return l.mid(l.size() - (cc ? 3 : 2)).join(QLatin1Char('.'));
}

QString Monitor::destinationOf(const QString &remote, const QString &scope, const QString &host, QString *sub) const
{
    if (scope == QLatin1String("tailscale")) {
        *sub = tr("Tailscale peer");
        return m_peerByIp.value(remote, remote);
    }
    if (scope == QLatin1String("lan")) {
        *sub = tr("Your network");
        return tr("Local network");
    }
    if (!host.isEmpty())
        return registrableDomain(host);
    const QString org = m_asn->lookup(remote);
    return org.isEmpty() ? remote : orgName(org);
}

static const QHash<QString, QPointF> &countryPoints()
{
    static const QHash<QString, QPointF> pts = [] {
        QHash<QString, QPointF> h;
        for (int i = 0; i < world::kCountryCount; ++i)
            h.insert(QString::fromLatin1(world::kCountries[i].iso), QPointF(world::kCountries[i].lon, world::kCountries[i].lat));
        return h;
    }();
    return pts;
}

static QString countryName(const QString &iso)
{
    const auto t = QLocale::codeToTerritory(iso);
    return t == QLocale::AnyTerritory ? iso : QLocale::territoryToString(t);
}

QString Monitor::flag(const QString &iso) const
{
    if (iso.size() != 2)
        return {};
    QString f;
    for (QChar ch : iso.toUpper())
        f += QString::fromUcs4(std::array<char32_t, 1>{char32_t(0x1F1E6 + (ch.unicode() - 'A'))}.data(), 1);
    return f;
}

QString Monitor::geoState() const
{
    switch (m_geo->state()) {
    case GeoDb::Ready: return QStringLiteral("ready");
    case GeoDb::Downloading: return QStringLiteral("downloading");
    case GeoDb::Failed: return QStringLiteral("failed");
    default: return QStringLiteral("missing");
    }
}

void Monitor::updateFlows(const QList<Connection> &list, qint64 now)
{
    struct Agg { double rate = 0; int conns = 0; QString sub, iso; };
    QHash<QString, FlowPrev> next;
    next.reserve(list.size());
    QHash<QString, Agg> appNow, destNow, routeNow, countryNow;
    QHash<QString, QHash<QString, double>> appDest;
    QHash<QString, Agg> appRoute, routeDest; // key "a\x1fb"
    bool bw = false;
    const QChar sep(0x1f);

    // Bypass check: with a VPN carrying the default route, internet flows should leave through
    // the tunnel. A flow on Wi-Fi / Ethernet from anything but the VPN's own transport goes around it.
    const bool fullTunnel = m_tunnel.value(QStringLiteral("active")).toBool();
    QHash<QString, const IfState *> ifByName, ifByAddr;
    if (fullTunnel)
        for (const IfState &st : std::as_const(m_if)) {
            ifByName.insert(st.info.name, &st);
            for (const QString &a : st.info.addrs)
                ifByAddr.insert(a, &st);
        }
    struct Bypass { int conns = 0; double rate = 0, best = -1; QString dest, via; };
    QHash<QString, Bypass> bypassNow;
    QHash<QString, History::Flow> recorded;

    for (const Connection &c : list) {
        if (c.remoteAddr.isEmpty())
            continue; // listening / unconnected
        const QString scope = addressScope(c.remoteAddr);
        if (scope == QLatin1String("loopback") || scope == QLatin1String("multicast"))
            continue;
        const QString app = c.process.isEmpty() ? tr("pid %1").arg(c.pid) : c.process;
        const bool freshApp = !m_apps.contains(app);
        AppAgg &agg = m_apps[app];
        double rx = 0, tx = 0;
        qint64 drx = 0, dtx = 0;
        if (c.rxBytes >= 0) {
            bw = true;
            const QString key = c.proto + c.localAddr + QString::number(c.localPort) + sep + c.remoteAddr
                + QString::number(c.remotePort) + sep + QString::number(c.pid);
            const auto prev = m_flowPrev.constFind(key);
            if (prev != m_flowPrev.cend() && now > prev->at) {
                drx = std::max<qint64>(0, c.rxBytes - prev->rx);
                dtx = std::max<qint64>(0, c.txBytes - prev->tx);
                const double dt = (now - prev->at) / 1000.0;
                rx = drx / dt;
                tx = dtx / dt;
                agg.rxTotal += drx;
                agg.txTotal += dtx;
            }
            next.insert(key, {c.rxBytes, c.txBytes, now});
        }
        const double rate = rx + tx;
        Agg &a = appNow[app];
        a.rate += rate;
        ++a.conns;
        agg.rxRate += rx; // reset below for apps seen this round
        agg.txRate += tx;

        QString sub;
        const QString host = scope == QLatin1String("internet") ? m_hosts.value(c.remoteAddr) : QString();
        const QString dest = destinationOf(c.remoteAddr, scope, host, &sub);
        QString iso;
        if (scope == QLatin1String("internet")) {
            iso = m_geo->lookup(c.remoteAddr);
            if (!iso.isEmpty()) {
                sub = countryName(iso);
                Agg &ca = countryNow[iso];
                ca.rate += rate;
                ++ca.conns;
            } else {
                sub = tr("Internet");
            }
        }
        History::Flow &hf = recorded[app + sep + dest];
        if (hf.app.isEmpty()) {
            hf.app = app;
            hf.dest = dest;
            hf.country = iso;
        }
        hf.rx += drx;
        hf.tx += dtx;
        ++hf.conns;
        if (freshApp && m_history->isNewApp(app)) {
            m_history->addEvent(QStringLiteral("new-app"), tr("%1 used the network for the first time").arg(app), dest);
            m_history->markKnown(app);
        }
        if (fullTunnel && scope == QLatin1String("internet")) {
            const IfState *fi = !c.iface.isEmpty() ? ifByName.value(c.iface) : ifByAddr.value(c.localAddr);
            if (fi && isPhysicalKind(fi->cls.kind) && !isVpnProcess(app)) {
                Bypass &b = bypassNow[app];
                ++b.conns;
                b.rate += rate;
                if (rate + 1e-6 > b.best) {
                    b.best = rate + 1e-6;
                    b.dest = dest;
                }
                b.via = fi->info.hint.isEmpty() ? fi->info.human : fi->info.hint;
            }
        }
        Agg &d = destNow[dest];
        d.rate += rate;
        ++d.conns;
        if (d.sub.isEmpty()) {
            d.sub = sub;
            d.iso = iso;
        }
        const QString route = flowRoute(c, scope);
        Agg &r = routeNow[route];
        r.rate += rate;
        ++r.conns;
        Agg &ar = appRoute[app + sep + route];
        ar.rate += rate;
        ++ar.conns;
        Agg &rd = routeDest[route + sep + dest];
        rd.rate += rate;
        ++rd.conns;
        appDest[app][dest] += rate + 1e-6; // ties broken by connection count
    }
    m_flowPrev = std::move(next);
    if (bw != m_bwSupported)
        m_bwSupported = bw;
    m_connCount = int(list.size());
    m_history->addFlows(recorded.values());

    // ---- bypass alert
    {
        const QString vpn = m_tunnel.value(QStringLiteral("label")).toString();
        QList<RowModel::Row> rows;
        for (auto it = bypassNow.cbegin(); it != bypassNow.cend(); ++it) {
            if (!m_bypassSince.contains(it.key())) {
                m_bypassSince.insert(it.key(), now);
                m_history->addEvent(QStringLiteral("bypass"), tr("%1 is bypassing %2").arg(it.key(), vpn),
                                    tr("Direct over %1 to %2").arg(it->via, it->dest));
            }
            rows.append({it.key(), it.key(), it->conns, it->rate, it->dest, it->via, double(now - m_bypassSince.value(it.key())) / 1000.0});
        }
        std::sort(rows.begin(), rows.end(), [](const RowModel::Row &a, const RowModel::Row &b) { return a[2].toInt() > b[2].toInt(); });
        const int before = m_bypassModel->count();
        m_bypassModel->apply(rows);
        if (before != m_bypassModel->count() || !rows.isEmpty())
            emit bypassChanged();
    }
    m_fleet->updateSelf();

    // ---- apps: rates, histories, bounded lifetime
    QList<RowModel::Row> appRows;
    for (auto it = m_apps.begin(); it != m_apps.end();) {
        AppAgg &agg = it.value();
        const auto cur = appNow.constFind(it.key());
        if (cur == appNow.cend()) {
            agg.rxRate = agg.txRate = 0;
            agg.conns = 0;
        } else {
            agg.conns = cur->conns;
            agg.lastSeen = now;
            const auto &dests = appDest[it.key()];
            double best = -1;
            for (auto d = dests.cbegin(); d != dests.cend(); ++d)
                if (d.value() > best) {
                    best = d.value();
                    agg.topDest = d.key();
                }
        }
        if (now - agg.lastSeen > 10 * 60 * 1000) { // gone for 10 minutes
            it = m_apps.erase(it);
            continue;
        }
        if (agg.hist.size() >= 60)
            agg.hist.removeFirst();
        agg.hist.append(agg.rxRate + agg.txRate);
        appRows.append({it.key(), it.key(), agg.rxRate, agg.txRate, agg.rxRate + agg.txRate, double(agg.rxTotal), double(agg.txTotal),
                        agg.conns, agg.topDest, toVariant(agg.hist),
                        (agg.rxRate + agg.txRate) * 1000.0 + agg.conns + (agg.rxTotal + agg.txTotal) / 1e12});
        ++it;
    }
    m_appModel->apply(appRows);
    // rates were accumulated into agg during the scan: reset for the next round
    for (AppAgg &agg : m_apps) {
        agg.rxRate = 0;
        agg.txRate = 0;
    }
    // (rows above already carry this round's rates)

    // ---- top apps for the overview
    auto rankOf = [](const Agg &a) { return a.rate * 1000.0 + a.conns; };
    QList<QPair<double, QString>> apps;
    for (auto it = appNow.cbegin(); it != appNow.cend(); ++it)
        apps.append({rankOf(it.value()), it.key()});
    std::sort(apps.begin(), apps.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    const double topRate = apps.isEmpty() ? 0 : appNow.value(apps.first().second).rate;
    m_topApps.clear();
    for (qsizetype i = 0; i < std::min<qsizetype>(5, apps.size()); ++i) {
        const Agg &a = appNow[apps[i].second];
        m_topApps.append(QVariantMap{{"name", apps[i].second}, {"rate", a.rate}, {"conns", a.conns},
                                     {"share", topRate > 0 ? a.rate / topRate : 0.0}});
    }

    // ---- traffic map: top apps -> routes -> top destinations, the rest folded into "other"
    constexpr int kApps = 7, kDests = 9;
    QHash<QString, QString> appNode, destNode;
    for (qsizetype i = 0; i < apps.size(); ++i)
        appNode.insert(apps[i].second, i < kApps ? QStringLiteral("a:") + apps[i].second : QStringLiteral("a:*"));
    QList<QPair<double, QString>> dests;
    for (auto it = destNow.cbegin(); it != destNow.cend(); ++it)
        dests.append({rankOf(it.value()), it.key()});
    std::sort(dests.begin(), dests.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    for (qsizetype i = 0; i < dests.size(); ++i)
        destNode.insert(dests[i].second, i < kDests ? QStringLiteral("d:") + dests[i].second : QStringLiteral("d:*"));

    m_graphNodes.clear();
    auto node = [&](const QString &key, int col, const QString &label, const QString &sub, const Agg &a, const QString &iso) {
        m_graphNodes.append(QVariantMap{{"key", key}, {"col", col}, {"label", label}, {"sub", sub}, {"rate", a.rate},
                                        {"conns", a.conns}, {"flag", iso}});
    };
    Agg otherApps, otherDests;
    for (qsizetype i = 0; i < apps.size(); ++i) {
        const Agg &a = appNow[apps[i].second];
        if (i < kApps) {
            node(QStringLiteral("a:") + apps[i].second, 0, apps[i].second, plural(a.conns, tr("connection"), tr("connections")), a, {});
        } else {
            otherApps.rate += a.rate;
            otherApps.conns += a.conns;
        }
    }
    if (apps.size() > kApps)
        node(QStringLiteral("a:*"), 0, plural(int(apps.size() - kApps), tr("other app"), tr("other apps")), plural(otherApps.conns, tr("connection"), tr("connections")), otherApps, {});
    QList<QPair<double, QString>> routes;
    for (auto it = routeNow.cbegin(); it != routeNow.cend(); ++it)
        routes.append({rankOf(it.value()), it.key()});
    std::sort(routes.begin(), routes.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    for (const auto &r : routes)
        node(QStringLiteral("r:") + r.second, 1, r.second, {}, routeNow[r.second], {});
    for (qsizetype i = 0; i < dests.size(); ++i) {
        const Agg &d = destNow[dests[i].second];
        if (i < kDests) {
            node(QStringLiteral("d:") + dests[i].second, 2, dests[i].second, d.sub, d, d.iso);
        } else {
            otherDests.rate += d.rate;
            otherDests.conns += d.conns;
        }
    }
    if (dests.size() > kDests)
        node(QStringLiteral("d:*"), 2, tr("%1 more").arg(dests.size() - kDests), plural(otherDests.conns, tr("connection"), tr("connections")), otherDests, {});

    QList<RowModel::Row> graphRows;
    for (const QVariant &v : std::as_const(m_graphNodes)) {
        const QVariantMap n = v.toMap();
        graphRows.append({n["key"], n["col"], n["label"], n["sub"], n["rate"], n["conns"], n["flag"]});
    }
    m_graphModel->apply(graphRows);

    QHash<QString, Agg> edges;
    for (auto it = appRoute.cbegin(); it != appRoute.cend(); ++it) {
        const QString app = it.key().section(sep, 0, 0), route = it.key().section(sep, 1);
        Agg &e = edges[appNode.value(app) + sep + QStringLiteral("r:") + route];
        e.rate += it->rate;
        e.conns += it->conns;
    }
    for (auto it = routeDest.cbegin(); it != routeDest.cend(); ++it) {
        const QString route = it.key().section(sep, 0, 0), dest = it.key().section(sep, 1);
        Agg &e = edges[QStringLiteral("r:") + route + sep + destNode.value(dest)];
        e.rate += it->rate;
        e.conns += it->conns;
    }
    m_graphEdges.clear();
    for (auto it = edges.cbegin(); it != edges.cend(); ++it)
        m_graphEdges.append(QVariantMap{{"from", it.key().section(sep, 0, 0)}, {"to", it.key().section(sep, 1)},
                                        {"rate", it->rate}, {"conns", it->conns}});

    // ---- world map
    const auto &pts = countryPoints();
    QList<QPair<double, QString>> cs;
    for (auto it = countryNow.cbegin(); it != countryNow.cend(); ++it)
        if (pts.contains(it.key()))
            cs.append({rankOf(it.value()), it.key()});
    std::sort(cs.begin(), cs.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    m_countries.clear();
    for (const auto &c : cs) {
        const Agg &a = countryNow[c.second];
        const QPointF p = pts.value(c.second);
        m_countries.append(QVariantMap{{"iso", c.second}, {"name", countryName(c.second)}, {"flag", c.second},
                                       {"lon", p.x()}, {"lat", p.y()}, {"rate", a.rate}, {"conns", a.conns}});
    }
    QList<RowModel::Row> countryRows;
    for (const QVariant &v : std::as_const(m_countries)) {
        const QVariantMap m = v.toMap();
        countryRows.append({m["iso"], m["name"], m["flag"], m["lat"], m["lon"], m["rate"], m["conns"],
                            m["rate"].toDouble() * 1000.0 + m["conns"].toInt()});
    }
    m_countryModel->apply(countryRows);

    QString home = m_egress.value(QStringLiteral("countryCode")).toString();
    if (!pts.contains(home))
        home = QLocale::territoryToCode(QLocale::system().territory());
    const QPointF hp = pts.value(home);
    m_origin = pts.contains(home)
        ? QVariantMap{{"iso", home}, {"name", countryName(home)}, {"flag", home}, {"lon", hp.x()}, {"lat", hp.y()}}
        : QVariantMap{};
    emit flowsChanged();
}

void Monitor::resolveHost(const QString &ip)
{
    if (m_hostPending.contains(ip))
        return;
    m_hostPending.insert(ip);
    if (m_hostInflight >= kMaxHostInflight) {
        m_hostQueue.append(ip);
        return;
    }
    ++m_hostInflight;
    QHostInfo::lookupHost(ip, this, [this, ip](const QHostInfo &info) {
        --m_hostInflight;
        m_hostPending.remove(ip);
        if (m_hosts.size() >= kMaxHostCache)
            m_hosts.clear();
        const QString name = info.error() == QHostInfo::NoError && info.hostName() != ip ? info.hostName() : QString();
        m_hosts.insert(ip, name); // negative results cached too; shown on the next sample
        while (m_hostInflight < kMaxHostInflight && !m_hostQueue.isEmpty()) {
            const QString next = m_hostQueue.takeFirst();
            m_hostPending.remove(next);
            resolveHost(next);
        }
    });
}

// ---------------------------------------------------------------- Tailscale

void Monitor::onTailscale(const QByteArray &json)
{
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    QVariantMap ts;
    if (root.isEmpty()) {
        ts = {{"available", true}, {"running", false}, {"state", tr("Not running")}};
        if (ts != m_tailscale) {
            m_tailscale = ts;
            emit tailscaleChanged();
        }
        m_peerModel->apply({});
        m_fleet->setTailnet({}, {}, {}, {}, {});
        return;
    }

    const QJsonObject self = root.value("Self").toObject();
    const QJsonObject tailnet = root.value("CurrentTailnet").toObject();
    const QJsonObject peers = root.value("Peer").toObject();
    const QString exitId = root.value("ExitNodeStatus").toObject().value("ID").toString();

    auto shortName = [](const QJsonObject &n) {
        const QString dns = n.value("DNSName").toString();
        const QString first = dns.section(QLatin1Char('.'), 0, 0);
        return first.isEmpty() ? n.value("HostName").toString() : first;
    };
    auto firstIp = [](const QJsonObject &n) {
        const QJsonArray ips = n.value("TailscaleIPs").toArray();
        return ips.isEmpty() ? QString() : ips.first().toString();
    };

    QList<RowModel::Row> rows;
    rows.reserve(peers.size());
    QString exitName;
    int online = 0, direct = 0;
    for (auto it = peers.begin(); it != peers.end(); ++it) {
        const QJsonObject p = it.value().toObject();
        const bool on = p.value("Online").toBool();
        const bool activeConn = p.value("Active").toBool();
        const QString cur = p.value("CurAddr").toString();
        const QString relay = p.value("Relay").toString();
        const bool isExit = p.value("ExitNode").toBool() || (!exitId.isEmpty() && p.value("ID").toString() == exitId);
        const QString name = shortName(p);
        QString conn;
        if (!on) conn = tr("offline");
        else if (!activeConn) conn = tr("idle");
        else if (!cur.isEmpty()) conn = tr("direct · %1").arg(cur);
        else conn = tr("relay · DERP %1").arg(relay);
        if (on) ++online;
        if (on && activeConn && !cur.isEmpty()) ++direct;
        if (isExit) exitName = name;
        rows.append({p.value("ID").toString(), name, p.value("DNSName").toString(), p.value("OS").toString(), firstIp(p), on, conn,
                     isExit, p.value("ExitNodeOption").toBool(), p.value("RxBytes").toDouble(), p.value("TxBytes").toDouble(),
                     QString(on ? QStringLiteral("0") : QStringLiteral("1")) + name.toLower()});
    }
    m_peerModel->apply(rows);
    m_peerByIp.clear();
    QList<Fleet::Peer> fleetPeers;
    for (auto it = peers.begin(); it != peers.end(); ++it) {
        const QJsonObject p = it.value().toObject();
        for (const QJsonValue ip : p.value("TailscaleIPs").toArray())
            m_peerByIp.insert(ip.toString(), shortName(p));
        Fleet::Peer fp;
        fp.id = p.value("ID").toString();
        fp.name = shortName(p);
        fp.os = p.value("OS").toString();
        fp.ip = firstIp(p);
        fp.online = p.value("Online").toBool();
        fp.active = p.value("Active").toBool();
        fp.curAddr = p.value("CurAddr").toString();
        fp.direct = !fp.curAddr.isEmpty();
        fp.relay = p.value("Relay").toString();
        fp.exitNode = p.value("ExitNode").toBool();
        fp.rx = p.value("RxBytes").toDouble();
        fp.tx = p.value("TxBytes").toDouble();
        fleetPeers.append(fp);
    }
    m_fleet->setTailnet(shortName(self), firstIp(self), self.value("OS").toString(), self.value("Relay").toString(), fleetPeers);

    ts = {{"available", true},
          {"running", root.value("BackendState").toString() == QLatin1String("Running")},
          {"state", root.value("BackendState").toString()},
          {"version", root.value("Version").toString().section(QLatin1Char('-'), 0, 0)},
          {"selfName", shortName(self)},
          {"selfIp", firstIp(self)},
          {"selfRelay", self.value("Relay").toString()},
          {"tailnet", tailnet.value("Name").toString()},
          {"magicDns", tailnet.value("MagicDNSEnabled").toBool()},
          {"magicDnsSuffix", tailnet.value("MagicDNSSuffix").toString()},
          {"exitNode", exitName},
          {"peersOnline", online},
          {"peersDirect", direct},
          {"peersTotal", int(peers.size())}};
    if (ts != m_tailscale) {
        const bool exitChanged = ts.value("exitNode") != m_tailscale.value("exitNode");
        const bool known = m_tailscale.contains(QStringLiteral("running")); // not the first status
        m_tailscale = ts;
        emit tailscaleChanged();
        if (exitChanged) {
            const QString ex = ts.value("exitNode").toString();
            if (known)
                m_history->addEvent(QStringLiteral("exit-node"), ex.isEmpty() ? tr("Tailscale exit node off") : tr("Tailscale exit node: %1").arg(ex));
            updateRoute();
            updateProviders();
        }
    }
}

// ---------------------------------------------------------------- privacy helpers

// The VPN's own encrypted transport legitimately uses the physical link.
bool Monitor::isVpnProcess(const QString &app) const
{
    const auto hit = m_vpnProcess.constFind(app);
    if (hit != m_vpnProcess.cend())
        return *hit;
    const QString l = app.toLower();
    bool vpn = false;
    for (const ProviderDef &p : providerDefs()) {
        if (l.startsWith(p.id) || l == p.name.toLower() || l.startsWith(p.name.toLower().section(QLatin1Char(' '), 0, 0))
            || std::any_of(p.processes.cbegin(), p.processes.cend(), [&](const QString &n) { return l.startsWith(n); })) {
            vpn = true;
            break;
        }
    }
    vpn = vpn || l.contains(QLatin1String("wireguard")) || l.contains(QLatin1String("openvpn")) || l.startsWith(QLatin1String("ipnextension"));
    if (m_vpnProcess.size() > 2000)
        m_vpnProcess.clear();
    m_vpnProcess.insert(app, vpn);
    return vpn;
}

LeakTest::Context Monitor::leakContext() const
{
    LeakTest::Context c;
    c.vpn = m_tunnel.value(QStringLiteral("active")).toBool();
    c.vpnName = m_tunnel.value(QStringLiteral("label")).toString();
    for (const IfState &st : m_if) {
        if (!st.info.up)
            continue;
        if (isPhysicalKind(st.cls.kind))
            c.physicalAddrs += st.info.addrs;
        else if (isTunnelKind(st.cls.kind) && st.info.routable
                 && std::any_of(st.info.addrs.cbegin(), st.info.addrs.cend(), [](const QString &a) { return a.contains(QLatin1Char(':')); }))
            c.tunnelHasV6 = true;
        if (m_routeIndex == st.info.index && !st.cls.provider.isEmpty())
            c.expectedLocation = m_providerStatus.value(st.cls.provider).location;
    }
    for (int i = 0; i < m_bypassModel->count(); ++i)
        c.bypassApps.append(m_bypassModel->data(m_bypassModel->index(i), m_bypassModel->role("app")).toString());
    if (c.vpn)
        for (const DnsServer &d : m_dnsRaw)
            if (d.scope.isEmpty() && addressScope(d.server) == QLatin1String("lan"))
                c.lanResolvers.append(d.server);
    return c;
}

QString Monitor::osKey() const
{
#if defined(Q_OS_MACOS)
    return QStringLiteral("macos");
#elif defined(Q_OS_WIN)
    return QStringLiteral("windows");
#elif defined(Q_OS_ANDROID)
    return QStringLiteral("android");
#elif defined(Q_OS_IOS)
    return QStringLiteral("ios");
#else
    return QStringLiteral("linux");
#endif
}

QJsonObject Monitor::snapshot() const
{
    auto arr = [](const QList<qreal> &l) {
        QJsonArray a;
        for (qsizetype i = std::max<qsizetype>(0, l.size() - 60); i < l.size(); ++i)
            a.append(std::round(l[i]));
        return a;
    };
    QJsonArray apps;
    for (const QVariant &v : m_topApps) {
        const QVariantMap m = v.toMap();
        apps.append(QJsonObject{{"name", m.value("name").toString()}, {"rate", m.value("rate").toDouble()}});
    }
    const QString iso = m_egress.value(QStringLiteral("countryCode")).toString();
    return QJsonObject{{"app", "egress"},
                       {"v", 1},
                       {"host", hostName()},
                       {"os", osKey()},
                       {"platform", platformName()},
                       {"rx", m_rx},
                       {"tx", m_tx},
                       {"rxHistory", arr(m_rxHist)},
                       {"txHistory", arr(m_txHist)},
                       {"link", m_link.value(QStringLiteral("label")).toString()},
                       {"tunnel", m_tunnel.value(QStringLiteral("label")).toString()},
                       {"tunnelActive", m_tunnel.value(QStringLiteral("active")).toBool()},
                       {"exitCountry", m_egress.value(QStringLiteral("country")).toString()},
                       {"exitIso", iso},
                       {"topApps", apps},
                       {"bypass", m_bypassModel->count()},
                       {"conns", m_connCount}};
}
