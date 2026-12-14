#pragma once

#include "Classifier.h"
#include "Fleet.h"
#include "History.h"
#include "LeakTest.h"
#include "RowModel.h"
#include "SortFilterModel.h"
#include "Types.h"

#include <QElapsedTimer>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QThread>
#include <QTimer>
#include <QJsonObject>
#include <QVariantMap>

class GeoDb;
class QNetworkAccessManager;
class Sampler;

// The app's single source of truth. Owns the sampler thread and turns raw snapshots into models.
class Monitor : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(bool connectionsEnabled READ connectionsEnabled WRITE setConnectionsEnabled NOTIFY connectionsEnabledChanged)
    Q_PROPERTY(QString hostName READ hostName CONSTANT)
    Q_PROPERTY(QString platformName READ platformName CONSTANT)

    Q_PROPERTY(RowModel *interfaces READ interfaces CONSTANT)
    Q_PROPERTY(RowModel *providers READ providers CONSTANT)
    Q_PROPERTY(SortFilterModel *connections READ connections CONSTANT)
    Q_PROPERTY(SortFilterModel *peers READ peers CONSTANT)

    Q_PROPERTY(QVariantMap link READ link NOTIFY routeChanged)
    Q_PROPERTY(QVariantMap tunnel READ tunnel NOTIFY routeChanged)
    Q_PROPERTY(QVariantList dns READ dns NOTIFY dnsChanged)
    Q_PROPERTY(QVariantMap egress READ egress NOTIFY egressChanged)
    Q_PROPERTY(QVariantMap tailscale READ tailscale NOTIFY tailscaleChanged)

    Q_PROPERTY(double rxRate READ rxRate NOTIFY ratesChanged)
    Q_PROPERTY(double txRate READ txRate NOTIFY ratesChanged)
    Q_PROPERTY(double tunnelRxRate READ tunnelRxRate NOTIFY ratesChanged)
    Q_PROPERTY(double tunnelTxRate READ tunnelTxRate NOTIFY ratesChanged)
    Q_PROPERTY(QList<qreal> rxHistory READ rxHistory NOTIFY ratesChanged)
    Q_PROPERTY(QList<qreal> txHistory READ txHistory NOTIFY ratesChanged)

    Q_PROPERTY(bool connectionsSupported READ connectionsSupported NOTIFY connectionsSupportedChanged)

    // Per-app bandwidth, traffic map and world map (fed by the flow sampler)
    Q_PROPERTY(SortFilterModel *apps READ apps CONSTANT)
    Q_PROPERTY(bool bandwidthSupported READ bandwidthSupported NOTIFY flowsChanged)
    Q_PROPERTY(QVariantList topApps READ topApps NOTIFY flowsChanged)
    Q_PROPERTY(QVariantList graphNodes READ graphNodes NOTIFY flowsChanged)
    Q_PROPERTY(QVariantList graphEdges READ graphEdges NOTIFY flowsChanged)
    Q_PROPERTY(QVariantList countries READ countries NOTIFY flowsChanged)
    Q_PROPERTY(RowModel *graphModel READ graphModel CONSTANT)
    Q_PROPERTY(SortFilterModel *countryModel READ countryModel CONSTANT)
    Q_PROPERTY(QVariantMap origin READ origin NOTIFY flowsChanged)
    Q_PROPERTY(QString geoState READ geoState NOTIFY geoStateChanged)

    // Privacy, history, tailnet machines, appearance
    Q_PROPERTY(RowModel *bypass READ bypass CONSTANT)
    Q_PROPERTY(int bypassCount READ bypassCount NOTIFY bypassChanged)
    Q_PROPERTY(LeakTest *leakTest READ leakTest CONSTANT)
    Q_PROPERTY(History *history READ history CONSTANT)
    Q_PROPERTY(Fleet *fleet READ fleet CONSTANT)
    Q_PROPERTY(QStringList supportedProviders READ supportedProviders CONSTANT)
    Q_PROPERTY(int appearance READ appearance WRITE setAppearance NOTIFY appearanceChanged) // 0 system, 1 light, 2 dark
    Q_PROPERTY(QString osKey READ osKey CONSTANT)

public:
    explicit Monitor(QObject *parent = nullptr);
    ~Monitor() override;

    bool active() const { return m_active; }
    void setActive(bool a);
    bool connectionsEnabled() const { return m_connEnabled; }
    void setConnectionsEnabled(bool e);
    QString hostName() const;
    QString platformName() const;

    RowModel *interfaces() const { return m_ifModel; }
    RowModel *providers() const { return m_providerModel; }
    SortFilterModel *connections() const { return m_connProxy; }
    SortFilterModel *peers() const { return m_peerProxy; }

    QVariantMap link() const { return m_link; }
    QVariantMap tunnel() const { return m_tunnel; }
    QVariantList dns() const { return m_dns; }
    QVariantMap egress() const { return m_egress; }
    QVariantMap tailscale() const { return m_tailscale; }

    double rxRate() const { return m_rx; }
    double txRate() const { return m_tx; }
    double tunnelRxRate() const { return m_tunRx; }
    double tunnelTxRate() const { return m_tunTx; }
    QList<qreal> rxHistory() const { return m_rxHist; }
    QList<qreal> txHistory() const { return m_txHist; }
    bool connectionsSupported() const { return m_connSupported; }

    SortFilterModel *apps() const { return m_appProxy; }
    bool bandwidthSupported() const { return m_bwSupported; }
    QVariantList topApps() const { return m_topApps; }
    QVariantList graphNodes() const { return m_graphNodes; }
    QVariantList graphEdges() const { return m_graphEdges; }
    QVariantList countries() const { return m_countries; }
    QVariantMap origin() const { return m_origin; }
    RowModel *graphModel() const { return m_graphModel; }
    SortFilterModel *countryModel() const { return m_countryProxy; }
    QString geoState() const;

    RowModel *bypass() const { return m_bypassModel; }
    int bypassCount() const { return int(m_bypassModel->count()); }
    LeakTest *leakTest() const { return m_leak; }
    History *history() const { return m_history; }
    Fleet *fleet() const { return m_fleet; }
    QStringList supportedProviders() const;
    int appearance() const { return m_appearance; }
    void setAppearance(int a);
    QString osKey() const;
    QJsonObject snapshot() const; // what this machine shares with its tailnet

    Q_INVOKABLE void refreshEgress();
    Q_INVOKABLE QString flag(const QString &iso) const;

signals:
    void activeChanged();
    void connectionsEnabledChanged();
    void routeChanged();
    void dnsChanged();
    void egressChanged();
    void tailscaleChanged();
    void ratesChanged();
    void connectionsSupportedChanged();
    void flowsChanged();
    void geoStateChanged();
    void bypassChanged();
    void appearanceChanged();

private:
    struct IfState {
        IfaceInfo info;
        IfaceClass cls;
        quint64 rx = 0, tx = 0;
        qint64 at = -1;
        double rxRate = 0, txRate = 0;
        QList<qreal> rxHist, txHist;
    };

    void onSample(const NetSample &s);
    void onConnections(const QList<Connection> &list, bool supported);
    void onTailscale(const QByteArray &json);
    void updateInterfaces(const NetSample &s);
    void updateRoute();
    void updateProviders();
    void resolveHost(const QString &ip);
    QString providerName(const QString &id) const;
    QString routeVia() const;
    QString flowRoute(const Connection &c, const QString &scope) const;
    QString destinationOf(const QString &remote, const QString &scope, const QString &host, QString *sub) const;
    void updateFlows(const QList<Connection> &list, qint64 now);
    void onProviders(const QList<ProviderStatus> &list);
    void applySamplerMode();
    bool isVpnProcess(const QString &app) const;
    LeakTest::Context leakContext() const;
    QString isoForLocation(const QString &location) const;

    QThread m_thread;
    Sampler *m_sampler = nullptr;
    bool m_active = false;
    bool m_connEnabled = false;

    QHash<int, IfState> m_if;
    int m_routeIndex = -1;
    QStringList m_processes;

    RowModel *m_ifModel;
    RowModel *m_providerModel;
    RowModel *m_connModel;
    RowModel *m_peerModel;
    SortFilterModel *m_connProxy;
    SortFilterModel *m_peerProxy;

    QVariantMap m_link, m_tunnel, m_egress, m_tailscale;
    QVariantList m_dns;
    QList<DnsServer> m_dnsRaw;
    QString m_routeSignature;
    QTimer m_egressDebounce;
    QNetworkAccessManager *m_net = nullptr;

    double m_rx = 0, m_tx = 0, m_tunRx = 0, m_tunTx = 0;
    QList<qreal> m_rxHist, m_txHist;
    bool m_connSupported = true;

    struct FlowPrev { qint64 rx = 0, tx = 0, at = 0; };
    struct AppAgg {
        double rxRate = 0, txRate = 0;
        qint64 rxTotal = 0, txTotal = 0; // bytes moved while the app was watched
        int conns = 0;
        QString topDest;
        QList<qreal> hist;
        qint64 lastSeen = 0;
    };
    GeoDb *m_geo;  // IP -> country
    GeoDb *m_asn;  // IP -> network owner (organisation)
    QElapsedTimer m_clock;
    QHash<QString, FlowPrev> m_flowPrev;
    QHash<QString, AppAgg> m_apps;
    QHash<QString, QString> m_peerByIp; // Tailscale IP -> peer name
    RowModel *m_appModel;
    RowModel *m_graphModel;
    RowModel *m_countryModel;
    SortFilterModel *m_countryProxy;
    SortFilterModel *m_appProxy;
    bool m_bwSupported = false;
    QVariantList m_topApps, m_graphNodes, m_graphEdges, m_countries;
    QVariantMap m_origin;

    // privacy / history / fleet
    RowModel *m_bypassModel;
    QHash<QString, qint64> m_bypassSince; // app -> first seen bypassing (ms, this tunnel session)
    QHash<QString, ProviderStatus> m_providerStatus;
    mutable QHash<QString, bool> m_vpnProcess;
    History *m_history;
    LeakTest *m_leak;
    Fleet *m_fleet;
    int m_appearance = 0;
    qint64 m_lastSampleMs = -1;
    int m_connCount = 0;

    QHash<QString, QString> m_hosts;   // reverse DNS cache (bounded)
    QSet<QString> m_hostPending;
    QStringList m_hostQueue;
    int m_hostInflight = 0;
};
