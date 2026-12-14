#include "GeoDb.h"

#include <QDate>
#include <QDir>
#include <QFileInfo>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>

#include <zlib.h>

static constexpr int kMaxCache = 20000;
static constexpr int kMaxAgeDays = 35;


static QByteArray gunzip(const QByteArray &gz)
{
    z_stream zs{};
    if (inflateInit2(&zs, 16 + MAX_WBITS) != Z_OK)
        return {};
    QByteArray out;
    out.reserve(gz.size() * 3);
    zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(gz.constData()));
    zs.avail_in = uInt(gz.size());
    char buf[1 << 16];
    int rc = Z_OK;
    while (rc == Z_OK) {
        zs.next_out = reinterpret_cast<Bytef *>(buf);
        zs.avail_out = sizeof buf;
        rc = inflate(&zs, Z_NO_FLUSH);
        out.append(buf, qsizetype(sizeof buf - zs.avail_out));
    }
    inflateEnd(&zs);
    return rc == Z_STREAM_END ? out : QByteArray();
}

// ------------------------------------------------------------------ MMDB data decoding

namespace {

struct Decoder {
    const uchar *base; // start of the section pointers are relative to
    qint64 size;

    // Reads the control byte(s) at off. Returns type, sets size and advances off past the header.
    int header(qint64 &off, quint32 &len) const
    {
        const uchar ctrl = base[off++];
        int type = ctrl >> 5;
        if (type == 1) { // pointer: size bits carry part of the value
            len = ctrl & 0x1f;
            return 1;
        }
        if (type == 0)
            type = 7 + base[off++];
        len = ctrl & 0x1f;
        if (len == 29) {
            len = 29 + base[off++];
        } else if (len == 30) {
            len = 285 + ((base[off] << 8) | base[off + 1]);
            off += 2;
        } else if (len == 31) {
            len = 65821 + ((base[off] << 16) | (base[off + 1] << 8) | base[off + 2]);
            off += 3;
        }
        return type;
    }

    quint32 pointer(qint64 &off, quint32 bits) const
    {
        const quint32 ss = (bits >> 3) & 0x3, v = bits & 0x7;
        const uchar *b = base + off;
        switch (ss) {
        case 0: off += 1; return (v << 8) | b[0];
        case 1: off += 2; return ((v << 16) | (b[0] << 8) | b[1]) + 2048;
        case 2: off += 3; return ((v << 24) | (b[0] << 16) | (b[1] << 8) | b[2]) + 526336;
        default: off += 4; return (quint32(b[0]) << 24) | (b[1] << 16) | (b[2] << 8) | b[3];
        }
    }

    quint64 uint(qint64 off, quint32 len) const
    {
        quint64 v = 0;
        for (quint32 i = 0; i < len; ++i)
            v = (v << 8) | base[off + i];
        return v;
    }

    // Skips one value at off (following no pointers).
    void skip(qint64 &off) const
    {
        quint32 len = 0;
        const int type = header(off, len);
        switch (type) {
        case 1: pointer(off, len); break;
        case 7: for (quint32 i = 0; i < len; ++i) { skip(off); skip(off); } break; // map
        case 11: for (quint32 i = 0; i < len; ++i) skip(off); break;              // array
        case 14: break;                                                          // bool
        case 3: off += 8; break;                                                 // double
        case 15: off += 4; break;                                                // float
        default: off += len; break;                                              // string, bytes, ints
        }
    }

    // Resolves pointers: returns the offset of the actual value.
    qint64 resolve(qint64 off) const
    {
        qint64 probe = off;
        quint32 len = 0;
        if (header(probe, len) == 1)
            return pointer(probe, len);
        return off;
    }

    QByteArray string(qint64 off) const
    {
        off = resolve(off);
        quint32 len = 0;
        if (header(off, len) != 2)
            return {};
        return QByteArray(reinterpret_cast<const char *>(base + off), len);
    }

    // In the map at off, finds key and returns the offset of its value (-1 if absent).
    qint64 find(qint64 off, const char *key) const
    {
        off = resolve(off);
        quint32 pairs = 0;
        if (header(off, pairs) != 7)
            return -1;
        for (quint32 i = 0; i < pairs; ++i) {
            const QByteArray k = string(off);
            skip(off); // key (string or pointer)
            if (k == key)
                return off;
            skip(off); // value
        }
        return -1;
    }
};

} // namespace

// ------------------------------------------------------------------ GeoDb

GeoDb::GeoDb(const QString &name, const QList<QByteArray> &path, QObject *parent)
    : QObject(parent), m_name(name), m_path(path)
{
}

QString GeoDb::path() const
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return dir + QStringLiteral("/dbip-%1-lite.mmdb").arg(m_name);
}

void GeoDb::setState(State s, const QString &error)
{
    m_error = error;
    if (s != m_state) {
        m_state = s;
        emit stateChanged();
    }
}

void GeoDb::ensure()
{
    if (m_state == Ready || m_state == Downloading)
        return;
    const QString file = path();
    const QFileInfo fi(file);
    const bool fresh = fi.exists() && fi.lastModified().daysTo(QDateTime::currentDateTime()) < kMaxAgeDays;
    if (fi.exists() && open(file)) {
        setState(Ready);
        if (fresh)
            return;
    }
    download(0);
}

void GeoDb::download(int monthsBack)
{
    if (!m_net) {
        m_net = new QNetworkAccessManager(this);
        m_net->setTransferTimeout(30000);
    }
    if (m_state != Ready)
        setState(Downloading);
    const QDate month = QDate::currentDate().addMonths(-monthsBack);
    const QUrl url(QStringLiteral("https://download.db-ip.com/free/dbip-%1-lite-%2.mmdb.gz").arg(m_name, month.toString(QStringLiteral("yyyy-MM"))));
    QNetworkReply *reply = m_net->get(QNetworkRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply, monthsBack] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            if (monthsBack == 0 && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 404)
                return download(1); // new month not published yet
            if (m_state != Ready)
                setState(Failed, reply->errorString());
            return;
        }
        const QByteArray gz = reply->readAll();
        // Decompress and write off the GUI thread, then reopen here.
        QThreadPool::globalInstance()->start([this, gz, file = path()] {
            const QByteArray db = gunzip(gz);
            bool ok = false;
            if (!db.isEmpty()) {
                QSaveFile out(file + QStringLiteral(".new"));
                ok = out.open(QIODevice::WriteOnly) && out.write(db) == db.size() && out.commit();
            }
            QMetaObject::invokeMethod(this, [this, ok] {
                if (!ok) {
                    if (m_state != Ready)
                        setState(Failed, tr("Could not unpack the geo database"));
                    return;
                }
                m_file.close();
                m_data = nullptr;
                QFile::remove(path());
                QFile::rename(path() + QStringLiteral(".new"), path());
                m_cache.clear();
                if (open(path()))
                    setState(Ready);
                else
                    setState(Failed, tr("Geo database is invalid"));
            }, Qt::QueuedConnection);
        });
    });
}

bool GeoDb::open(const QString &path)
{
    m_file.close();
    m_data = nullptr;
    m_file.setFileName(path);
    if (!m_file.open(QIODevice::ReadOnly))
        return false;
    m_size = m_file.size();
    m_data = m_file.map(0, m_size);
    if (!m_data)
        return false;

    // Metadata follows the last "\xAB\xCD\xEFMaxMind.com" marker.
    static const QByteArray marker = QByteArray::fromHex("abcdef") + "MaxMind.com";
    const QByteArray tail = QByteArray::fromRawData(reinterpret_cast<const char *>(m_data), m_size);
    const qint64 at = tail.lastIndexOf(marker);
    if (at < 0)
        return false;
    const qint64 metaStart = at + marker.size();
    const Decoder meta{m_data + metaStart, m_size - metaStart};
    auto metaUint = [&](const char *key) -> quint64 {
        qint64 off = meta.find(0, key);
        if (off < 0)
            return 0;
        off = meta.resolve(off);
        quint32 len = 0;
        meta.header(off, len);
        return meta.uint(off, len);
    };
    m_nodeCount = quint32(metaUint("node_count"));
    m_recordSize = int(metaUint("record_size"));
    m_ipVersion = int(metaUint("ip_version"));
    if (!m_nodeCount || (m_recordSize != 24 && m_recordSize != 28 && m_recordSize != 32))
        return false;
    m_dataStart = qint64(m_recordSize) * 2 / 8 * m_nodeCount + 16;

    // IPv4 addresses live under ::/96 in an IPv6 tree.
    m_v4Start = 0;
    if (m_ipVersion == 6)
        for (int i = 0; i < 96 && m_v4Start < m_nodeCount; ++i)
            m_v4Start = readNode(m_v4Start, 0);
    return true;
}

quint32 GeoDb::readNode(quint32 node, int bit) const
{
    const uchar *b = m_data + qint64(node) * m_recordSize * 2 / 8;
    switch (m_recordSize) {
    case 24:
        b += bit * 3;
        return (b[0] << 16) | (b[1] << 8) | b[2];
    case 28:
        if (bit == 0)
            return ((b[3] & 0xF0) << 20) | (b[0] << 16) | (b[1] << 8) | b[2];
        return ((b[3] & 0x0F) << 24) | (b[4] << 16) | (b[5] << 8) | b[6];
    default:
        b += bit * 4;
        return (quint32(b[0]) << 24) | (b[1] << 16) | (b[2] << 8) | b[3];
    }
}

bool GeoDb::lookupOffset(const quint8 *addr, int bits, quint32 *dataOffset) const
{
    quint32 node = bits == 32 && m_ipVersion == 6 ? m_v4Start : 0;
    for (int i = 0; i < bits && node < m_nodeCount; ++i)
        node = readNode(node, (addr[i >> 3] >> (7 - (i & 7))) & 1);
    if (node <= m_nodeCount)
        return false; // == node_count means "no data"
    *dataOffset = node - m_nodeCount - 16;
    return true;
}

QString GeoDb::valueAt(quint32 dataOffset) const
{
    const Decoder d{m_data + m_dataStart, m_size - m_dataStart};
    qint64 off = dataOffset;
    for (const QByteArray &key : m_path) {
        off = d.find(off, key.constData());
        if (off < 0)
            return {};
    }
    return QString::fromUtf8(d.string(off));
}

QString GeoDb::lookup(const QString &ip)
{
    if (m_state != Ready)
        return {};
    const auto hit = m_cache.constFind(ip);
    if (hit != m_cache.cend())
        return *hit;

    QString result;
    const QHostAddress a(ip);
    quint32 off = 0;
    bool ok = false;
    const quint32 v4 = a.toIPv4Address(&ok);
    if (ok) {
        const quint8 bytes[4] = {quint8(v4 >> 24), quint8(v4 >> 16), quint8(v4 >> 8), quint8(v4)};
        if (lookupOffset(bytes, 32, &off))
            result = valueAt(off);
    } else if (a.protocol() == QAbstractSocket::IPv6Protocol && m_ipVersion == 6) {
        const Q_IPV6ADDR v6 = a.toIPv6Address();
        if (lookupOffset(v6.c, 128, &off))
            result = valueAt(off);
    }
    if (m_cache.size() >= kMaxCache)
        m_cache.clear();
    m_cache.insert(ip, result);
    return result;
}
