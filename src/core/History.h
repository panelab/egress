#pragma once

#include "RowModel.h"

#include <QHash>
#include <QSet>
#include <QObject>
#include <QQmlEngine>
#include <QThread>
#include <QTimer>
#include <QVariantList>

class HistoryStore;

// Rewind: what the network did over the last 7 days.
//
// The GUI side (this class) only accumulates small in-memory buckets and posts batches; every
// SQLite read and write happens on HistoryStore's own thread. Queries are async and the newest
// request wins. Nothing is queried unless a view is watching.
class History : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool recording READ recording WRITE setRecording NOTIFY recordingChanged)
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)
    Q_PROPERTY(int range READ range WRITE setRange NOTIFY rangeChanged)       // seconds shown
    Q_PROPERTY(QList<qreal> rx READ rx NOTIFY timelineChanged)                // bytes/s per bar
    Q_PROPERTY(QList<qreal> tx READ tx NOTIFY timelineChanged)
    Q_PROPERTY(QList<qreal> tunnel READ tunnel NOTIFY timelineChanged)
    Q_PROPERTY(qint64 start READ start NOTIFY timelineChanged)                 // unix seconds of bar 0
    Q_PROPERTY(int step READ step NOTIFY timelineChanged)                      // seconds per bar
    Q_PROPERTY(QVariantList events READ events NOTIFY timelineChanged)
    Q_PROPERTY(int selFrom READ selFrom NOTIFY selectionChanged)               // bar index, -1 = whole range
    Q_PROPERTY(int selTo READ selTo NOTIFY selectionChanged)
    Q_PROPERTY(RowModel *apps READ apps CONSTANT)
    Q_PROPERTY(RowModel *destinations READ destinations CONSTANT)
    Q_PROPERTY(QVariantMap totals READ totals NOTIFY detailChanged)
    Q_PROPERTY(qint64 diskBytes READ diskBytes NOTIFY diskBytesChanged)
    Q_PROPERTY(qint64 since READ since NOTIFY diskBytesChanged)               // oldest record, unix seconds

public:
    explicit History(QObject *parent = nullptr);
    ~History() override;

    bool recording() const { return m_recording; }
    void setRecording(bool r);
    bool watching() const { return m_watching; }
    void setWatching(bool w);
    int range() const { return m_range; }
    void setRange(int secs);
    QList<qreal> rx() const { return m_rx; }
    QList<qreal> tx() const { return m_tx; }
    QList<qreal> tunnel() const { return m_tun; }
    qint64 start() const { return m_start; }
    int step() const { return m_step; }
    QVariantList events() const { return m_events; }
    int selFrom() const { return m_selFrom; }
    int selTo() const { return m_selTo; }
    RowModel *apps() const { return m_apps; }
    RowModel *destinations() const { return m_dests; }
    QVariantMap totals() const { return m_totals; }
    qint64 diskBytes() const { return m_diskBytes; }
    qint64 since() const { return m_since; }

    Q_INVOKABLE void select(int from, int to); // bar indexes, inclusive
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void erase();

    // Feeding (GUI thread, cheap: in-memory accumulation only)
    void addTraffic(double rxBytes, double txBytes, double tunnelBytes);
    struct Flow { QString app, dest, country; qint64 rx = 0, tx = 0; int conns = 0; };
    void addFlows(const QList<Flow> &flows);
    void addEvent(const QString &kind, const QString &title, const QString &detail = {});
    // Seen for the first time ever (false until the store has loaded, and on the very first run).
    bool isNewApp(const QString &app) const { return m_ready && !m_firstRun && !m_knownApps.contains(app); }
    void markKnown(const QString &app) { m_knownApps.insert(app); }
    bool ready() const { return m_ready; }
    void flush();

signals:
    void recordingChanged();
    void watchingChanged();
    void rangeChanged();
    void timelineChanged();
    void selectionChanged();
    void detailChanged();
    void diskBytesChanged();
    void readyChanged();

private:
    void flushTraffic();
    void flushFlows();
    void queryTimeline();
    void queryDetail();

    QThread m_thread;
    HistoryStore *m_store;
    bool m_recording = true;
    bool m_watching = false;
    bool m_ready = false;
    bool m_firstRun = true;
    QSet<QString> m_knownApps;

    // pending writes
    qint64 m_trafficBucket = 0;
    double m_bRx = 0, m_bTx = 0, m_bTun = 0;
    qint64 m_flowMinute = 0;
    QHash<QString, Flow> m_minute; // key app \x1f dest
    QVariantList m_pendingTraffic, m_pendingFlows, m_pendingEvents;
    QTimer m_flushTimer, m_refreshTimer;

    // view state
    int m_range = 3600;
    QList<qreal> m_rx, m_tx, m_tun;
    qint64 m_start = 0;
    int m_step = 30;
    QVariantList m_events;
    int m_selFrom = -1, m_selTo = -1;
    RowModel *m_apps;
    RowModel *m_dests;
    QVariantMap m_totals;
    qint64 m_diskBytes = 0, m_since = 0;
    int m_timelineReq = 0, m_detailReq = 0;
};

// SQLite on its own thread. Plain QVariant payloads keep the cross-thread API small.
class HistoryStore : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    ~HistoryStore() override;

public slots:
    void open(const QString &path);
    void write(const QVariantList &traffic, const QVariantList &flows, const QVariantList &events);
    void timeline(int id, qint64 from, qint64 to, int step);
    void detail(int id, qint64 from, qint64 to);
    void erase();

signals:
    void opened(const QStringList &knownApps, bool firstRun);
    void stats(qint64 diskBytes, qint64 since);
    void timelineReady(int id, const QVariantList &rx, const QVariantList &tx, const QVariantList &tun, const QVariantList &events);
    void detailReady(int id, const QVariantList &apps, const QVariantList &dests, const QVariantMap &totals);

private:
    void purge();
    void emitStats();

    QString m_conn;
    QString m_path;
    qint64 m_lastPurge = 0;
};
