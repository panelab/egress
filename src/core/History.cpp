#include "History.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>

static constexpr qint64 kKeepSecs = 7 * 24 * 3600;
static constexpr int kTrafficBucket = 10; // seconds
static constexpr int kFlowBucket = 60;
static constexpr int kDestsPerApp = 8;    // per minute, the rest is folded away
static constexpr int kBars = 120;

static qint64 nowSecs() { return QDateTime::currentSecsSinceEpoch(); }

History::History(QObject *parent)
    : QObject(parent)
    , m_store(new HistoryStore)
    , m_apps(new RowModel({"key", "name", "rx", "tx", "total", "conns", "topDest", "share"}, this))
    , m_dests(new RowModel({"key", "name", "country", "total", "conns", "apps", "share"}, this))
{
    m_recording = QSettings().value(QStringLiteral("history/recording"), true).toBool();

    m_store->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_store, &QObject::deleteLater);
    connect(m_store, &HistoryStore::opened, this, [this](const QStringList &apps, bool firstRun) {
        m_knownApps = QSet<QString>(apps.cbegin(), apps.cend());
        m_firstRun = firstRun;
        m_ready = true;
        emit readyChanged();
    });
    connect(m_store, &HistoryStore::stats, this, [this](qint64 bytes, qint64 since) {
        m_diskBytes = bytes;
        m_since = since;
        emit diskBytesChanged();
    });
    connect(m_store, &HistoryStore::timelineReady, this,
            [this](int id, const QVariantList &rx, const QVariantList &tx, const QVariantList &tun, const QVariantList &ev) {
                if (id != m_timelineReq)
                    return; // a newer request is on its way
                auto toReals = [](const QVariantList &l) {
                    QList<qreal> r;
                    r.reserve(l.size());
                    for (const QVariant &v : l)
                        r.append(v.toDouble());
                    return r;
                };
                m_rx = toReals(rx);
                m_tx = toReals(tx);
                m_tun = toReals(tun);
                m_events = ev;
                emit timelineChanged();
            });
    connect(m_store, &HistoryStore::detailReady, this,
            [this](int id, const QVariantList &apps, const QVariantList &dests, const QVariantMap &totals) {
                if (id != m_detailReq)
                    return;
                QList<RowModel::Row> a, d;
                for (const QVariant &v : apps)
                    a.append(v.toList());
                for (const QVariant &v : dests)
                    d.append(v.toList());
                m_apps->apply(a);
                m_dests->apply(d);
                m_totals = totals;
                emit detailChanged();
            });
    m_thread.setObjectName(QStringLiteral("history"));
    m_thread.start(QThread::LowPriority);

    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    QMetaObject::invokeMethod(m_store, [s = m_store, path = dir + QStringLiteral("/history.sqlite")] { s->open(path); }, Qt::QueuedConnection);

    // Writes are batched: one transaction a minute keeps disk wake-ups rare.
    m_flushTimer.setInterval(60 * 1000);
    m_flushTimer.setTimerType(Qt::VeryCoarseTimer);
    connect(&m_flushTimer, &QTimer::timeout, this, &History::flush);
    m_flushTimer.start();

    // While a view watches, follow "now" every 10 s.
    m_refreshTimer.setInterval(10 * 1000);
    m_refreshTimer.setTimerType(Qt::CoarseTimer);
    connect(&m_refreshTimer, &QTimer::timeout, this, [this] {
        flush(); // the open view shows the bucket in progress too
        refresh();
    });
}

History::~History()
{
    // Last write must land before the store thread stops.
    flushTraffic();
    if (m_flowMinute)
        flushFlows();
    if (!m_pendingTraffic.isEmpty() || !m_pendingFlows.isEmpty() || !m_pendingEvents.isEmpty())
        QMetaObject::invokeMethod(m_store, [s = m_store, t = m_pendingTraffic, f = m_pendingFlows, e = m_pendingEvents] { s->write(t, f, e); },
                                  Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait();
}

void History::setRecording(bool r)
{
    if (r == m_recording)
        return;
    m_recording = r;
    QSettings().setValue(QStringLiteral("history/recording"), r);
    emit recordingChanged();
}

void History::setWatching(bool w)
{
    if (w == m_watching)
        return;
    m_watching = w;
    if (w) {
        flush(); // show the latest minute too
        refresh();
        m_refreshTimer.start();
    } else {
        m_refreshTimer.stop();
    }
    emit watchingChanged();
}

void History::setRange(int secs)
{
    secs = std::clamp(secs, 600, int(kKeepSecs));
    if (secs == m_range)
        return;
    m_range = secs;
    m_selFrom = m_selTo = -1;
    emit rangeChanged();
    emit selectionChanged();
    refresh();
}

void History::select(int from, int to)
{
    if (from > to)
        std::swap(from, to);
    from = std::max(0, from);
    to = std::min(kBars - 1, to);
    if (from == m_selFrom && to == m_selTo)
        return;
    m_selFrom = from;
    m_selTo = to;
    emit selectionChanged();
    queryDetail();
}

void History::clearSelection()
{
    if (m_selFrom < 0)
        return;
    m_selFrom = m_selTo = -1;
    emit selectionChanged();
    queryDetail();
}

void History::refresh()
{
    queryTimeline();
    queryDetail();
}

void History::erase()
{
    m_pendingTraffic.clear();
    m_pendingFlows.clear();
    m_pendingEvents.clear();
    m_minute.clear();
    m_knownApps.clear();
    QMetaObject::invokeMethod(m_store, &HistoryStore::erase, Qt::QueuedConnection);
    refresh();
}

void History::queryTimeline()
{
    // Bars align to whole steps so they don't shimmer as "now" advances.
    m_step = std::max(kTrafficBucket, int(m_range / kBars / kTrafficBucket) * kTrafficBucket);
    const qint64 end = (nowSecs() / m_step + 1) * m_step;
    m_start = end - qint64(m_step) * kBars;
    const int id = ++m_timelineReq;
    QMetaObject::invokeMethod(m_store, [s = m_store, id, from = m_start, end, step = m_step] { s->timeline(id, from, end, step); },
                              Qt::QueuedConnection);
}

void History::queryDetail()
{
    const qint64 from = m_selFrom < 0 ? m_start : m_start + qint64(m_selFrom) * m_step;
    const qint64 to = m_selFrom < 0 ? m_start + qint64(kBars) * m_step : m_start + qint64(m_selTo + 1) * m_step;
    const int id = ++m_detailReq;
    QMetaObject::invokeMethod(m_store, [s = m_store, id, from, to] { s->detail(id, from, to); }, Qt::QueuedConnection);
}

void History::addTraffic(double rxBytes, double txBytes, double tunnelBytes)
{
    if (!m_recording)
        return;
    const qint64 bucket = nowSecs() / kTrafficBucket * kTrafficBucket;
    if (bucket != m_trafficBucket) {
        flushTraffic();
        m_trafficBucket = bucket;
    }
    m_bRx += rxBytes;
    m_bTx += txBytes;
    m_bTun += tunnelBytes;
}

void History::flushTraffic()
{
    if (m_trafficBucket && (m_bRx > 0 || m_bTx > 0 || m_bTun > 0))
        m_pendingTraffic.append(QVariant(QVariantList{m_trafficBucket, qint64(m_bRx), qint64(m_bTx), qint64(m_bTun)}));
    m_bRx = m_bTx = m_bTun = 0;
}

void History::addFlows(const QList<Flow> &flows)
{
    if (!m_recording)
        return;
    const qint64 minute = nowSecs() / kFlowBucket * kFlowBucket;
    if (minute != m_flowMinute) {
        flushFlows();
        m_flowMinute = minute;
    }
    const QChar sep(0x1f);
    for (const Flow &f : flows) {
        Flow &m = m_minute[f.app + sep + f.dest];
        if (m.app.isEmpty()) {
            m.app = f.app;
            m.dest = f.dest;
            m.country = f.country;
        }
        m.rx += f.rx;
        m.tx += f.tx;
        m.conns = std::max(m.conns, f.conns); // peak concurrent connections in the minute
    }
}

void History::flushFlows()
{
    if (m_minute.isEmpty())
        return;
    // Keep each app's busiest destinations for the minute.
    QHash<QString, QList<const Flow *>> byApp;
    for (const Flow &f : std::as_const(m_minute))
        byApp[f.app].append(&f);
    for (auto it = byApp.begin(); it != byApp.end(); ++it) {
        auto &l = it.value();
        std::sort(l.begin(), l.end(), [](const Flow *a, const Flow *b) {
            return a->rx + a->tx != b->rx + b->tx ? a->rx + a->tx > b->rx + b->tx : a->conns > b->conns;
        });
        for (qsizetype i = 0; i < std::min<qsizetype>(kDestsPerApp, l.size()); ++i) {
            const Flow *f = l[i];
            m_pendingFlows.append(QVariant(QVariantList{m_flowMinute, f->app, f->dest, f->country, f->rx, f->tx, f->conns}));
        }
        m_knownApps.insert(it.key());
    }
    m_minute.clear();
}

void History::addEvent(const QString &kind, const QString &title, const QString &detail)
{
    if (!m_recording)
        return;
    m_pendingEvents.append(QVariant(QVariantList{nowSecs(), kind, title, detail}));
    // Events are rare and worth seeing at once in an open timeline.
    if (m_watching)
        QTimer::singleShot(500, this, [this] {
            flush();
            refresh();
        });
}

void History::flush()
{
    flushTraffic();
    if (m_flowMinute)
        flushFlows();
    if (m_pendingTraffic.isEmpty() && m_pendingFlows.isEmpty() && m_pendingEvents.isEmpty())
        return;
    QMetaObject::invokeMethod(m_store,
                              [s = m_store, t = std::exchange(m_pendingTraffic, {}), f = std::exchange(m_pendingFlows, {}),
                               e = std::exchange(m_pendingEvents, {})] { s->write(t, f, e); },
                              Qt::QueuedConnection);
}

// ---------------------------------------------------------------- store (history thread)

HistoryStore::~HistoryStore()
{
    if (!m_conn.isEmpty()) {
        QSqlDatabase::database(m_conn).close();
        const QString c = m_conn;
        m_conn.clear();
        QSqlDatabase::removeDatabase(c);
    }
}

void HistoryStore::open(const QString &path)
{
    m_path = path;
    m_conn = QStringLiteral("history");
    const bool existed = QFileInfo::exists(path);
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_conn);
    db.setDatabaseName(path);
    if (!db.open()) {
        qWarning("history: %s", qPrintable(db.lastError().text()));
        return;
    }
    QSqlQuery q(db);
    q.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
    q.exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
    q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS traffic(t INTEGER PRIMARY KEY, rx INTEGER, tx INTEGER, tun INTEGER)"));
    q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS flows(t INTEGER, app TEXT, dest TEXT, country TEXT, rx INTEGER, tx INTEGER, conns INTEGER)"));
    q.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS flows_t ON flows(t)"));
    q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS events(t INTEGER, kind TEXT, title TEXT, detail TEXT)"));
    q.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS events_t ON events(t)"));
    purge();

    QStringList apps;
    q.exec(QStringLiteral("SELECT DISTINCT app FROM flows"));
    while (q.next())
        apps.append(q.value(0).toString());
    emit opened(apps, !existed || apps.isEmpty());
    emitStats();
}

void HistoryStore::purge()
{
    const qint64 now = nowSecs();
    if (now - m_lastPurge < 3600)
        return;
    m_lastPurge = now;
    QSqlQuery q(QSqlDatabase::database(m_conn));
    const qint64 cut = now - kKeepSecs;
    for (const char *t : {"traffic", "flows", "events"}) {
        q.prepare(QStringLiteral("DELETE FROM %1 WHERE t < ?").arg(QLatin1String(t)));
        q.addBindValue(cut);
        q.exec();
    }
}

void HistoryStore::emitStats()
{
    QSqlQuery q(QSqlDatabase::database(m_conn));
    qint64 since = 0;
    if (q.exec(QStringLiteral("SELECT MIN(t) FROM traffic")) && q.next())
        since = q.value(0).toLongLong();
    const qint64 bytes = QFileInfo(m_path).size() + QFileInfo(m_path + QStringLiteral("-wal")).size();
    emit stats(bytes, since);
}

void HistoryStore::write(const QVariantList &traffic, const QVariantList &flows, const QVariantList &events)
{
    QSqlDatabase db = QSqlDatabase::database(m_conn);
    if (!db.isOpen())
        return;
    db.transaction();
    QSqlQuery q(db);
    // A bucket can be written twice (flush mid-bucket): add to it.
    q.prepare(QStringLiteral("INSERT INTO traffic(t, rx, tx, tun) VALUES(?, ?, ?, ?) "
                             "ON CONFLICT(t) DO UPDATE SET rx = rx + excluded.rx, tx = tx + excluded.tx, tun = tun + excluded.tun"));
    for (const QVariant &v : traffic) {
        const QVariantList r = v.toList();
        for (const QVariant &x : r)
            q.addBindValue(x);
        q.exec();
    }
    q.prepare(QStringLiteral("INSERT INTO flows(t, app, dest, country, rx, tx, conns) VALUES(?, ?, ?, ?, ?, ?, ?)"));
    for (const QVariant &v : flows) {
        const QVariantList r = v.toList();
        for (const QVariant &x : r)
            q.addBindValue(x);
        q.exec();
    }
    q.prepare(QStringLiteral("INSERT INTO events(t, kind, title, detail) VALUES(?, ?, ?, ?)"));
    for (const QVariant &v : events) {
        const QVariantList r = v.toList();
        for (const QVariant &x : r)
            q.addBindValue(x);
        q.exec();
    }
    db.commit();
    purge();
    emitStats();
}

void HistoryStore::timeline(int id, qint64 from, qint64 to, int step)
{
    QVariantList rx, tx, tun, events;
    const int n = int((to - from) / step);
    for (int i = 0; i < n; ++i) {
        rx.append(0.0);
        tx.append(0.0);
        tun.append(0.0);
    }
    QSqlQuery q(QSqlDatabase::database(m_conn));
    q.prepare(QStringLiteral("SELECT (t - ?) / ? AS i, SUM(rx), SUM(tx), SUM(tun) FROM traffic WHERE t >= ? AND t < ? GROUP BY i"));
    q.addBindValue(from);
    q.addBindValue(step);
    q.addBindValue(from);
    q.addBindValue(to);
    if (q.exec())
        while (q.next()) {
            const int i = q.value(0).toInt();
            if (i < 0 || i >= n)
                continue;
            rx[i] = q.value(1).toDouble() / step; // average bytes/s over the bar
            tx[i] = q.value(2).toDouble() / step;
            tun[i] = q.value(3).toDouble() / step;
        }
    q.prepare(QStringLiteral("SELECT t, kind, title, detail FROM events WHERE t >= ? AND t < ? ORDER BY t DESC LIMIT 300"));
    q.addBindValue(from);
    q.addBindValue(to);
    if (q.exec())
        while (q.next())
            events.append(QVariantMap{{"t", q.value(0)}, {"index", int((q.value(0).toLongLong() - from) / step)}, {"kind", q.value(1)},
                                      {"title", q.value(2)}, {"detail", q.value(3)}});
    emit timelineReady(id, rx, tx, tun, events);
}

void HistoryStore::detail(int id, qint64 from, qint64 to)
{
    QSqlQuery q(QSqlDatabase::database(m_conn));
    // Busiest destination per app, by bytes then connections.
    QHash<QString, QString> topDest;
    q.prepare(QStringLiteral("SELECT app, dest, SUM(rx + tx) AS b, SUM(conns) AS c FROM flows WHERE t >= ? AND t < ? "
                             "GROUP BY app, dest ORDER BY b DESC, c DESC"));
    q.addBindValue(from);
    q.addBindValue(to);
    if (q.exec())
        while (q.next())
            if (!topDest.contains(q.value(0).toString()))
                topDest.insert(q.value(0).toString(), q.value(1).toString());

    QVariantList apps, dests;
    double peak = 0, total = 0;
    q.prepare(QStringLiteral("SELECT app, SUM(rx), SUM(tx), MAX(conns) FROM flows WHERE t >= ? AND t < ? "
                             "GROUP BY app ORDER BY SUM(rx + tx) DESC, MAX(conns) DESC LIMIT 60"));
    q.addBindValue(from);
    q.addBindValue(to);
    if (q.exec())
        while (q.next()) {
            const double rx = q.value(1).toDouble(), tx = q.value(2).toDouble();
            peak = std::max(peak, rx + tx);
            total += rx + tx;
            const QString app = q.value(0).toString();
            apps.append(QVariant(QVariantList{app, app, rx, tx, rx + tx, q.value(3).toInt(), topDest.value(app), 0.0}));
        }
    for (QVariant &v : apps) {
        QVariantList r = v.toList();
        r[7] = peak > 0 ? r[4].toDouble() / peak : 0.0;
        v = r;
    }

    double dpeak = 0;
    q.prepare(QStringLiteral("SELECT dest, MAX(country), SUM(rx + tx), MAX(conns), COUNT(DISTINCT app) FROM flows WHERE t >= ? AND t < ? "
                             "GROUP BY dest ORDER BY SUM(rx + tx) DESC, MAX(conns) DESC LIMIT 60"));
    q.addBindValue(from);
    q.addBindValue(to);
    if (q.exec())
        while (q.next()) {
            const double b = q.value(2).toDouble();
            dpeak = std::max(dpeak, b);
            dests.append(QVariant(QVariantList{q.value(0), q.value(0), q.value(1), b, q.value(3).toInt(), q.value(4).toInt(), 0.0}));
        }
    for (QVariant &v : dests) {
        QVariantList r = v.toList();
        r[6] = dpeak > 0 ? r[3].toDouble() / dpeak : 0.0;
        v = r;
    }

    QVariantMap totals{{"apps", int(apps.size())}, {"bytes", total}, {"from", from}, {"to", to}};
    q.prepare(QStringLiteral("SELECT SUM(rx), SUM(tx) FROM traffic WHERE t >= ? AND t < ?"));
    q.addBindValue(from);
    q.addBindValue(to);
    if (q.exec() && q.next()) {
        totals.insert(QStringLiteral("rx"), q.value(0).toDouble());
        totals.insert(QStringLiteral("tx"), q.value(1).toDouble());
    }
    emit detailReady(id, apps, dests, totals);
}

void HistoryStore::erase()
{
    QSqlQuery q(QSqlDatabase::database(m_conn));
    for (const char *t : {"traffic", "flows", "events"})
        q.exec(QStringLiteral("DELETE FROM %1").arg(QLatin1String(t)));
    q.exec(QStringLiteral("VACUUM"));
    emitStats();
}
