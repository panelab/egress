#include "LeakTest.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSet>

#include <memory>
#include <QTimer>
#include <QUuid>

LeakTest::LeakTest(ContextFn context, LookupFn country, LookupFn org, QObject *parent)
    : QObject(parent), m_context(std::move(context)), m_country(std::move(country)), m_org(std::move(org))
{
}

QString LeakTest::countryName(const QString &iso) const
{
    const auto t = QLocale::codeToTerritory(iso);
    return t == QLocale::AnyTerritory ? iso : QLocale::territoryToString(t);
}

void LeakTest::setStep(const QString &id, const QString &status, const QString &detail)
{
    for (QVariant &v : m_steps) {
        QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("id")) == id) {
            m.insert(QStringLiteral("status"), status);
            m.insert(QStringLiteral("detail"), detail);
            v = m;
        }
    }
    emit changed();
}

void LeakTest::run()
{
    if (m_running)
        return;
    if (!m_net) {
        m_net = new QNetworkAccessManager(this);
        m_net->setTransferTimeout(7000);
    }
    m_ctx = m_context();
    m_running = true;
    ++m_generation;
    m_v4 = {};
    m_v6 = {};
    m_dnsDone = false;
    m_resolvers.clear();
    m_verdict.clear();
    m_summary.clear();
    auto step = [](const char *id, const QString &title) {
        return QVariant(QVariantMap{{"id", QLatin1String(id)}, {"title", title}, {"status", QStringLiteral("running")}, {"detail", QString()}});
    };
    m_steps = {step("ipv4", tr("Public IPv4 address")), step("ipv6", tr("IPv6 leak")), step("dns", tr("DNS leak")),
               step("location", tr("Exit location")), step("bypass", tr("Apps bypassing the VPN"))};
    emit changed();

    trace(QStringLiteral("https://1.1.1.1/cdn-cgi/trace"), &m_v4);                   // IPv4 only
    trace(QStringLiteral("https://[2606:4700:4700::1111]/cdn-cgi/trace"), &m_v6);     // IPv6 only
    dnsLeak();
}

void LeakTest::trace(const QString &url, Trace *out)
{
    QNetworkRequest req{QUrl(url)};
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    req.setTransferTimeout(5000);
    QNetworkReply *r = m_net->get(req);
    connect(r, &QNetworkReply::finished, this, [this, r, out, gen = m_generation] {
        r->deleteLater();
        if (gen != m_generation)
            return;
        out->done = true;
        if (r->error() == QNetworkReply::NoError) {
            for (const QByteArray &line : r->readAll().split('\n')) {
                if (line.startsWith("ip="))
                    out->ip = QString::fromUtf8(line.mid(3));
                else if (line.startsWith("loc="))
                    out->iso = QString::fromUtf8(line.mid(4));
            }
            out->ok = !out->ip.isEmpty();
            out->org = m_org(out->ip);
        }
        maybeFinish();
    });
}

void LeakTest::dnsLeak()
{
    // Resolving a random name under Mullvad's test zone makes the resolvers you actually use
    // query Mullvad's authoritative server; the API then lists who asked. Two names widen the
    // sample when the OS spreads lookups across resolvers.
    const QStringList ids = {QUuid::createUuid().toString(QUuid::Id128), QUuid::createUuid().toString(QUuid::Id128)};
    auto pending = std::make_shared<int>(int(ids.size()));
    const int gen = m_generation;
    for (const QString &id : ids) {
        QNetworkRequest req{QUrl(QStringLiteral("https://%1.dnsleak.am.i.mullvad.net/").arg(id))};
        req.setTransferTimeout(5000);
        QNetworkReply *r = m_net->get(req);
        connect(r, &QNetworkReply::finished, this, [this, r, pending, ids, gen] {
            r->deleteLater();
            if (gen != m_generation || --*pending > 0)
                return;
            // Give the authoritative server a moment to record the queries.
            QTimer::singleShot(1200, this, [this, ids, gen] {
                auto left = std::make_shared<int>(int(ids.size()));
                auto seen = std::make_shared<QSet<QString>>();
                for (const QString &id : ids) {
                    QNetworkReply *q = m_net->get(QNetworkRequest(QUrl(QStringLiteral("https://am.i.mullvad.net/dnsleak/") + id)));
                    connect(q, &QNetworkReply::finished, this, [this, q, left, seen, gen] {
                        q->deleteLater();
                        if (gen != m_generation)
                            return;
                        for (const QJsonValue v : QJsonDocument::fromJson(q->readAll()).array()) {
                            const QJsonObject o = v.toObject();
                            const QString ip = o.value(QStringLiteral("ip")).toString();
                            if (ip.isEmpty() || seen->contains(ip))
                                continue;
                            seen->insert(ip);
                            const QString iso = m_country(ip);
                            const QString org = o.value(QStringLiteral("organization")).toString();
                            m_resolvers.append(QVariantMap{{"ip", ip},
                                                           {"iso", iso},
                                                           {"country", iso.isEmpty() ? o.value(QStringLiteral("country")).toString() : countryName(iso)},
                                                           {"org", m_org(ip).isEmpty() ? org : m_org(ip)},
                                                           {"vpnDns", o.value(QStringLiteral("mullvad_dns")).toBool()}});
                        }
                        if (--*left == 0) {
                            m_dnsDone = true;
                            maybeFinish();
                        }
                    });
                }
            });
        });
    }
}

void LeakTest::maybeFinish()
{
    const Context &c = m_ctx;
    if (m_v4.done)
        setStep(QStringLiteral("ipv4"), m_v4.ok ? QStringLiteral("info") : QStringLiteral("warn"),
                m_v4.ok ? QStringList{m_v4.ip, countryName(m_v4.iso), m_v4.org}.filter(QRegularExpression(QStringLiteral("."))).join(QStringLiteral(" · "))
                        : tr("Couldn't reach Cloudflare over IPv4"));
    if (!(m_v4.done && m_v6.done && m_dnsDone))
        return;

    // ---- IPv6
    if (!m_v6.ok) {
        setStep(QStringLiteral("ipv6"), c.vpn ? QStringLiteral("pass") : QStringLiteral("info"),
                c.vpn ? tr("No IPv6 route, so nothing can leak over it") : tr("No IPv6 connectivity"));
    } else if (!c.vpn) {
        setStep(QStringLiteral("ipv6"), QStringLiteral("info"),
                QStringList{m_v6.ip, countryName(m_v6.iso), m_v6.org}.filter(QRegularExpression(QStringLiteral("."))).join(QStringLiteral(" · ")));
    } else if (c.physicalAddrs.contains(m_v6.ip)) {
        setStep(QStringLiteral("ipv6"), QStringLiteral("fail"),
                tr("IPv6 leaves through your own network (%1), outside %2").arg(m_v6.ip, c.vpnName));
    } else if (m_v4.ok && (m_v6.iso != m_v4.iso || (!c.tunnelHasV6 && !m_v6.org.isEmpty() && m_v6.org != m_v4.org))) {
        setStep(QStringLiteral("ipv6"), QStringLiteral("warn"),
                tr("IPv6 exits in %1 via %2, IPv4 in %3 via %4").arg(countryName(m_v6.iso), m_v6.org, countryName(m_v4.iso), m_v4.org));
    } else {
        setStep(QStringLiteral("ipv6"), QStringLiteral("pass"), tr("IPv6 also goes through %1 · %2").arg(c.vpnName, m_v6.ip));
    }

    // ---- DNS
    QStringList outside, all;
    for (const QVariant &v : std::as_const(m_resolvers)) {
        const QVariantMap r = v.toMap();
        const QString who = r.value(QStringLiteral("org")).toString() + QStringLiteral(" (") + r.value(QStringLiteral("country")).toString() + QLatin1Char(')');
        if (!all.contains(who))
            all.append(who);
        if (c.vpn && m_v4.ok && !r.value(QStringLiteral("iso")).toString().isEmpty() && r.value(QStringLiteral("iso")) != m_v4.iso
            && !r.value(QStringLiteral("vpnDns")).toBool() && !outside.contains(who))
            outside.append(who);
    }
    if (m_resolvers.isEmpty())
        setStep(QStringLiteral("dns"), QStringLiteral("warn"), tr("Couldn't reach the DNS test service"));
    else if (!c.vpn)
        setStep(QStringLiteral("dns"), QStringLiteral("info"), tr("Lookups are answered by %1").arg(all.join(QStringLiteral(", "))));
    else if (!outside.isEmpty())
        setStep(QStringLiteral("dns"), QStringLiteral("fail"), tr("Lookups also reach %1, outside the VPN's exit country").arg(outside.join(QStringLiteral(", "))));
    else if (!c.lanResolvers.isEmpty())
        setStep(QStringLiteral("dns"), QStringLiteral("warn"),
                tr("Resolvers match the exit, but the system still lists %1 on your local network").arg(c.lanResolvers.join(QStringLiteral(", "))));
    else
        setStep(QStringLiteral("dns"), QStringLiteral("pass"), tr("All lookups come from %1").arg(all.join(QStringLiteral(", "))));

    // ---- location
    const QString exit = m_v4.ok ? countryName(m_v4.iso) : QString();
    if (!m_v4.ok)
        setStep(QStringLiteral("location"), QStringLiteral("skip"), tr("Exit unknown"));
    else if (!c.vpn)
        setStep(QStringLiteral("location"), QStringLiteral("info"), tr("No VPN: sites see you in %1 via %2").arg(exit, m_v4.org));
    else if (c.expectedLocation.isEmpty())
        setStep(QStringLiteral("location"), QStringLiteral("pass"), tr("Sites see you in %1 via %2").arg(exit, m_v4.org));
    else if (c.expectedLocation.contains(exit, Qt::CaseInsensitive) || c.expectedLocation.contains(m_v4.iso, Qt::CaseInsensitive))
        setStep(QStringLiteral("location"), QStringLiteral("pass"), tr("Exit in %1, as %2 reports").arg(exit, c.vpnName));
    else
        setStep(QStringLiteral("location"), QStringLiteral("warn"),
                tr("Sites see %1, but %2 says %3").arg(exit, c.vpnName, c.expectedLocation));

    // ---- bypass
    if (!c.vpn)
        setStep(QStringLiteral("bypass"), QStringLiteral("skip"), tr("Connect a VPN to check"));
    else if (c.bypassApps.isEmpty())
        setStep(QStringLiteral("bypass"), QStringLiteral("pass"), tr("Every app goes through %1").arg(c.vpnName));
    else
        setStep(QStringLiteral("bypass"), QStringLiteral("fail"), tr("%1 going around %2").arg(c.bypassApps.join(QStringLiteral(", ")), c.vpnName));

    // ---- verdict
    int worst = 0; // 0 pass, 1 warn, 2 fail
    int problems = 0;
    for (const QVariant &v : std::as_const(m_steps)) {
        const QString s = v.toMap().value(QStringLiteral("status")).toString();
        if (s == QLatin1String("fail")) {
            worst = 2;
            ++problems;
        } else if (s == QLatin1String("warn")) {
            worst = std::max(worst, 1);
            ++problems;
        }
    }
    if (!c.vpn) {
        m_verdict = QStringLiteral("info");
        m_summary = m_v4.ok ? tr("No VPN is on. Sites see %1 in %2.").arg(m_v4.ip, exit) : tr("No VPN is on.");
    } else if (worst == 0) {
        m_verdict = QStringLiteral("pass");
        m_summary = tr("No leaks. Everything goes through %1.").arg(c.vpnName);
    } else {
        m_verdict = worst == 2 ? QStringLiteral("fail") : QStringLiteral("warn");
        m_summary = problems == 1 ? tr("1 problem found with %1.").arg(c.vpnName) : tr("%1 problems found with %2.").arg(problems).arg(c.vpnName);
    }
    m_running = false;
    m_ranAt = QDateTime::currentDateTime();
    emit changed();
    emit finished(m_verdict, m_summary);
}
