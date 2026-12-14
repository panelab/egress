#pragma once

#include <QFile>
#include <QHash>
#include <QObject>

class QNetworkAccessManager;

// IP -> ISO country code, from the free DB-IP "IP to Country Lite" database (CC BY 4.0) in MaxMind
// DB format. The file is downloaded once a month into the app data folder, memory-mapped, and read
// with a minimal MMDB decoder. Lookups are cached per address.
class GeoDb : public QObject
{
    Q_OBJECT
public:
    enum State { Missing, Downloading, Ready, Failed };
    Q_ENUM(State)

    // name: DB-IP lite database ("country" or "asn"); path: keys to the wanted string in each record
    GeoDb(const QString &name, const QList<QByteArray> &path, QObject *parent = nullptr);

    State state() const { return m_state; }
    QString error() const { return m_error; }
    void ensure(); // load from disk, download if missing or stale

    QString lookup(const QString &ip); // "" when unknown

signals:
    void stateChanged();

private:
    bool open(const QString &path);
    void download(int monthsBack);
    void setState(State s, const QString &error = {});

    bool lookupOffset(const quint8 *addr, int bits, quint32 *dataOffset) const;
    quint32 readNode(quint32 node, int bit) const;
    QString valueAt(quint32 dataOffset) const;
    QString path() const;

    QString m_name;
    QList<QByteArray> m_path;
    State m_state = Missing;
    QString m_error;
    QNetworkAccessManager *m_net = nullptr;
    QFile m_file;
    const uchar *m_data = nullptr;
    qint64 m_size = 0;
    quint32 m_nodeCount = 0;
    int m_recordSize = 0;
    int m_ipVersion = 0;
    qint64 m_dataStart = 0;
    quint32 m_v4Start = 0;
    QHash<QString, QString> m_cache;
};
