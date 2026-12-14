#include "Sampler.h"

#include "Classifier.h"
#include "platform/Platform.h"

#include <QNetworkInterface>
#include <QTimer>

#include <algorithm>

static constexpr int kTickMs = 1000;    // counters (rates)
static constexpr int kSlowEvery = 3;    // interfaces, route, DNS, processes, Tailscale
static constexpr int kConnEvery = 2;    // sockets, only while the Connections page is open
static constexpr int kHintsEvery = 60;  // hardware port names rarely change
static constexpr int kProvidersEvery = 9; // VPN client CLIs: every ~9 s in the foreground
static constexpr int kBackgroundTickMs = 5000;

void Sampler::start()
{
    m_clock.start();
    m_timer = new QTimer(this);
    m_timer->setInterval(kTickMs);
    m_timer->setTimerType(Qt::CoarseTimer);
    connect(m_timer, &QTimer::timeout, this, &Sampler::tick);
}

void Sampler::setMode(bool foreground, bool background)
{
    if (foreground == m_foreground && background == m_background)
        return;
    const bool wasRunning = m_foreground || m_background;
    m_foreground = foreground;
    m_background = background;
    apply();
    if (!wasRunning && (foreground || background)) {
        m_tick = 0; // first tick is a full one
        tick();
    }
}

void Sampler::apply()
{
    if (!m_foreground && !m_background) {
        m_timer->stop();
        return;
    }
    m_timer->setInterval(m_foreground ? kTickMs : kBackgroundTickMs);
    if (!m_timer->isActive())
        m_timer->start();
}

void Sampler::setConnectionsEnabled(bool enabled)
{
    const bool was = m_connections;
    m_connections = enabled;
    if (enabled && !was && (m_foreground || m_background)) {
        bool supported = false;
        const QList<Connection> list = platform::connections(&supported);
        emit connectionsSampled(list, supported);
    }
}

void Sampler::tick()
{
    NetSample s;
    s.counters = platform::interfaceCounters();
    s.msecs = m_clock.elapsed();

    // In the background every tick is a full one (they are 5 s apart).
    const quint64 slowEvery = m_foreground ? kSlowEvery : 1;
    const quint64 connEvery = m_foreground ? kConnEvery : 1;
    const quint64 provEvery = m_foreground ? kProvidersEvery : 2;
    if (m_tick % slowEvery == 0) {
        s.slow = true;
        if (m_tick % (m_foreground ? kHintsEvery : 12) == 0)
            m_hints = platform::interfaceHints();
        const QList<QNetworkInterface> all = QNetworkInterface::allInterfaces();
        s.ifaces.reserve(all.size());
        for (const QNetworkInterface &ni : all) {
            IfaceInfo f;
            f.index = ni.index();
            f.name = ni.name();
            f.human = ni.humanReadableName();
            f.hint = m_hints.value(f.index);
            f.type = int(ni.type());
            f.up = ni.flags().testFlag(QNetworkInterface::IsUp) && ni.flags().testFlag(QNetworkInterface::IsRunning);
            for (const QNetworkAddressEntry &e : ni.addressEntries()) {
                const QHostAddress ip = e.ip();
                if (ip.isLinkLocal())
                    continue;
                if (!ip.isLoopback())
                    f.routable = true;
                f.addrs.append(ip.toString());
            }
            // IPv4 first: it is what people recognise
            std::stable_partition(f.addrs.begin(), f.addrs.end(), [](const QString &a) { return !a.contains(QLatin1Char(':')); });
            s.ifaces.append(f);
        }
        s.routeIndex = platform::internetRouteIndex();
        s.dns = platform::dnsServers();
        s.processes = platform::processNames();
    }
    emit sampled(s);

    if (s.slow) {
        const QString ts = platform::tailscaleBinary();
        if (!ts.isEmpty()) {
            const QByteArray json = platform::run(ts, {QStringLiteral("status"), QStringLiteral("--json")});
            emit tailscaleSampled(json);
        }
    }

    if (s.slow && m_tick % provEvery == 0) {
        // Only ask clients whose process runs: each CLI call costs a process launch.
        QSet<QString> running;
        for (const ProviderDef &p : providerDefs())
            for (const QString &proc : std::as_const(s.processes))
                if (std::any_of(p.processes.cbegin(), p.processes.cend(), [&](const QString &n) { return proc.startsWith(n); })) {
                    running.insert(p.id);
                    break;
                }
        emit providersSampled(platform::providerStatus(running));
    }

    if (m_connections && m_tick % connEvery == 0) {
        bool supported = false;
        const QList<Connection> list = platform::connections(&supported);
        emit connectionsSampled(list, supported);
    }
    ++m_tick;
}
