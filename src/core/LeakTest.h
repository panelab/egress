#pragma once

#include <QDateTime>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

// One-click privacy check: public IPv4 and IPv6 exits, which resolvers answer DNS lookups, whether
// the exit matches the VPN's location, and whether any app goes around the tunnel.
// Contacts Cloudflare's trace endpoint and Mullvad's public DNS-leak service, only when run.
class LeakTest : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QVariantList steps READ steps NOTIFY changed)
    Q_PROPERTY(QString verdict READ verdict NOTIFY changed)   // "", pass, warn, fail, info
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QDateTime ranAt READ ranAt NOTIFY changed)
    Q_PROPERTY(QVariantList resolvers READ resolvers NOTIFY changed) // {ip, country, iso, org}

public:
    struct Context {
        bool vpn = false;              // a tunnel carries the default route
        QString vpnName;
        QString expectedLocation;      // what the VPN client says ("Sweden, Gothenburg"), may be empty
        QStringList physicalAddrs;     // addresses on Wi-Fi / Ethernet / cellular
        bool tunnelHasV6 = false;
        QStringList bypassApps;
        QStringList lanResolvers;      // configured resolvers on the local network
    };
    using ContextFn = std::function<Context()>;
    using LookupFn = std::function<QString(const QString &ip)>;

    LeakTest(ContextFn context, LookupFn country, LookupFn org, QObject *parent = nullptr);

    bool running() const { return m_running; }
    QVariantList steps() const { return m_steps; }
    QString verdict() const { return m_verdict; }
    QString summary() const { return m_summary; }
    QDateTime ranAt() const { return m_ranAt; }
    QVariantList resolvers() const { return m_resolvers; }

    Q_INVOKABLE void run();

signals:
    void changed();
    void finished(const QString &verdict, const QString &summary);

private:
    struct Trace { bool done = false, ok = false; QString ip, iso, org; };
    void setStep(const QString &id, const QString &status, const QString &detail);
    void trace(const QString &url, Trace *out);
    void dnsLeak();
    void maybeFinish();
    QString countryName(const QString &iso) const;

    ContextFn m_context;
    LookupFn m_country, m_org;
    QNetworkAccessManager *m_net = nullptr;
    Context m_ctx;
    bool m_running = false;
    Trace m_v4, m_v6;
    bool m_dnsDone = false;
    QVariantList m_steps, m_resolvers;
    QString m_verdict, m_summary;
    QDateTime m_ranAt;
    int m_generation = 0;
};
