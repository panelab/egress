#pragma once

#include "Types.h"

#include <QElapsedTimer>
#include <QObject>

class QTimer;

// Lives on its own thread. Every OS read, process launch and /proc walk happens here; the GUI
// thread only receives finished snapshots through queued signals.
//
// Two cadences: foreground (window visible) ticks every second; background (window hidden but
// history recording on) ticks every 5 s and does a full read each time.
class Sampler : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

public slots:
    void start();
    void setMode(bool foreground, bool background);
    void setConnectionsEnabled(bool enabled);
    void tick();

signals:
    void sampled(const NetSample &sample);
    void connectionsSampled(const QList<Connection> &connections, bool supported);
    void tailscaleSampled(const QByteArray &statusJson);
    void providersSampled(const QList<ProviderStatus> &status);

private:
    void apply();

    QTimer *m_timer = nullptr;
    QElapsedTimer m_clock;
    QHash<int, QString> m_hints;
    quint64 m_tick = 0;
    bool m_foreground = false;
    bool m_background = false;
    bool m_connections = false;
};
