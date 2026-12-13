#include "zip.h"
#include <QFile>
#include <QDateTime>
#include <QSaveFile>

namespace Zip {

namespace {

struct BitReader {
    const uchar *data;
    int size;
    int pos;
    quint32 buf;
    int cnt;
    bool err;
    int bits(int need)
    {
        while (cnt < need) {
            if (pos >= size) { err = true; return 0; }
            buf |= quint32(data[pos++]) << cnt;
            cnt += 8;
        }
        int v = int(buf & ((1u << need) - 1));
        buf >>= need;
        cnt -= need;
        return v;
    }
};

struct Huffman {
    short count[16];
    short symbol[320];
};

void build(Huffman &h, const short *length, int n)
{
    for (int i = 0; i < 16; ++i) h.count[i] = 0;
    for (int s = 0; s < n; ++s) h.count[length[s]]++;
    short offs[16];
    offs[1] = 0;
    for (int len = 1; len < 15; ++len) offs[len + 1] = offs[len] + h.count[len];
    for (int s = 0; s < n; ++s)
        if (length[s] != 0) h.symbol[offs[length[s]]++] = short(s);
}

int decode(BitReader &s, const Huffman &h)
{
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; ++len) {
        code |= s.bits(1);
        if (s.err) return -1;
        int count = h.count[len];
        if (code - count < first) return h.symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

const short kLenBase[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
const short kLenExt[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
const short kDistBase[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
const short kDistExt[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};

bool codes(BitReader &s, QByteArray &out, const Huffman &lencode, const Huffman &distcode)
{
    for (;;) {
        int sym = decode(s, lencode);
        if (sym < 0) return false;
        if (sym < 256) {
            out.append(char(sym));
        } else if (sym == 256) {
            return true;
        } else {
            sym -= 257;
            if (sym >= 29) return false;
            int len = kLenBase[sym] + s.bits(kLenExt[sym]);
            int dsym = decode(s, distcode);
            if (dsym < 0 || dsym >= 30) return false;
            int dist = kDistBase[dsym] + s.bits(kDistExt[dsym]);
            if (s.err || dist > out.size()) return false;
            int from = out.size() - dist;
            for (int i = 0; i < len; ++i) out.append(out.at(from + i));
        }
    }
}

bool fixedBlock(BitReader &s, QByteArray &out)
{
    static Huffman lencode, distcode;
    static bool ready = false;
    if (!ready) {
        short lengths[288];
        int sym = 0;
        for (; sym < 144; ++sym) lengths[sym] = 8;
        for (; sym < 256; ++sym) lengths[sym] = 9;
        for (; sym < 280; ++sym) lengths[sym] = 7;
        for (; sym < 288; ++sym) lengths[sym] = 8;
        build(lencode, lengths, 288);
        for (sym = 0; sym < 30; ++sym) lengths[sym] = 5;
        build(distcode, lengths, 30);
        ready = true;
    }
    return codes(s, out, lencode, distcode);
}

bool dynamicBlock(BitReader &s, QByteArray &out)
{
    static const short order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    short lengths[320];
    int nlen = s.bits(5) + 257;
    int ndist = s.bits(5) + 1;
    int ncode = s.bits(4) + 4;
    if (s.err || nlen > 286 || ndist > 30) return false;
    int index;
    for (index = 0; index < ncode; ++index) lengths[order[index]] = short(s.bits(3));
    for (; index < 19; ++index) lengths[order[index]] = 0;
    Huffman lencode, distcode;
    build(lencode, lengths, 19);
    index = 0;
    while (index < nlen + ndist) {
        int sym = decode(s, lencode);
        if (sym < 0) return false;
        if (sym < 16) {
            lengths[index++] = short(sym);
        } else {
            short len = 0;
            if (sym == 16) {
                if (index == 0) return false;
                len = lengths[index - 1];
                sym = 3 + s.bits(2);
            } else if (sym == 17) {
                sym = 3 + s.bits(3);
            } else {
                sym = 11 + s.bits(7);
            }
            if (index + sym > nlen + ndist) return false;
            while (sym--) lengths[index++] = len;
        }
    }
    if (lengths[256] == 0) return false;
    build(lencode, lengths, nlen);
    build(distcode, lengths + nlen, ndist);
    return codes(s, out, lencode, distcode);
}

quint16 rd16(const QByteArray &d, int p) { return quint16(uchar(d[p]) | (uchar(d[p + 1]) << 8)); }
quint32 rd32(const QByteArray &d, int p) { return quint32(rd16(d, p)) | (quint32(rd16(d, p + 2)) << 16); }
void wr16(QByteArray &d, quint16 v) { d.append(char(v & 0xff)); d.append(char(v >> 8)); }
void wr32(QByteArray &d, quint32 v) { wr16(d, quint16(v & 0xffff)); wr16(d, quint16(v >> 16)); }

} // namespace

bool inflate(const QByteArray &compressed, QByteArray &out, int expectedSize)
{
    out.clear();
    if (expectedSize > 0) out.reserve(expectedSize);
    BitReader s;
    s.data = reinterpret_cast<const uchar *>(compressed.constData());
    s.size = compressed.size();
    s.pos = 0; s.buf = 0; s.cnt = 0; s.err = false;
    int last;
    do {
        last = s.bits(1);
        int type = s.bits(2);
        if (s.err) return false;
        bool ok;
        if (type == 0) {
            s.buf = 0; s.cnt = 0;
            if (s.pos + 4 > s.size) return false;
            int len = s.data[s.pos] | (s.data[s.pos + 1] << 8);
            int nlen = s.data[s.pos + 2] | (s.data[s.pos + 3] << 8);
            s.pos += 4;
            if (len != (~nlen & 0xffff) || s.pos + len > s.size) return false;
            out.append(reinterpret_cast<const char *>(s.data + s.pos), len);
            s.pos += len;
            ok = true;
        } else if (type == 1) {
            ok = fixedBlock(s, out);
        } else if (type == 2) {
            ok = dynamicBlock(s, out);
        } else {
            ok = false;
        }
        if (!ok) return false;
    } while (!last);
    return true;
}

quint32 crc32(const QByteArray &data)
{
    static quint32 table[256];
    static bool init = false;
    if (!init) {
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        init = true;
    }
    quint32 crc = 0xFFFFFFFFu;
    const uchar *p = reinterpret_cast<const uchar *>(data.constData());
    for (int i = 0; i < data.size(); ++i) crc = table[(crc ^ p[i]) & 0xff] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

bool Reader::open(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        m_error = QStringLiteral("Cannot open %1: %2").arg(path, f.errorString());
        return false;
    }
    return setData(f.readAll());
}

bool Reader::setData(const QByteArray &data)
{
    m_data = data;
    m_entries.clear();
    m_order.clear();
    const int n = m_data.size();
    int eocd = -1;
    for (int p = n - 22; p >= 0 && p >= n - 22 - 65535; --p) {
        if (rd32(m_data, p) == 0x06054b50u) { eocd = p; break; }
    }
    if (eocd < 0) { m_error = QStringLiteral("Not a ZIP/XLSX file (no central directory)"); return false; }
    int count = rd16(m_data, eocd + 10);
    int p = int(rd32(m_data, eocd + 16));
    for (int i = 0; i < count; ++i) {
        if (p + 46 > n || rd32(m_data, p) != 0x02014b50u) { m_error = QStringLiteral("Corrupt central directory"); return false; }
        Entry e;
        quint16 flags = rd16(m_data, p + 8);
        e.method = rd16(m_data, p + 10);
        e.compSize = rd32(m_data, p + 20);
        e.size = rd32(m_data, p + 24);
        int nameLen = rd16(m_data, p + 28), extraLen = rd16(m_data, p + 30), commentLen = rd16(m_data, p + 32);
        e.offset = rd32(m_data, p + 42);
        QByteArray rawName = m_data.mid(p + 46, nameLen);
        QString name = (flags & 0x800) ? QString::fromUtf8(rawName) : QString::fromLatin1(rawName);
        m_entries.insert(name, e);
        m_order << name;
        p += 46 + nameLen + extraLen + commentLen;
    }
    return true;
}

QByteArray Reader::read(const QString &name, bool *ok) const
{
    if (ok) *ok = false;
    QMap<QString, Entry>::const_iterator it = m_entries.constFind(name);
    if (it == m_entries.constEnd()) {
        // Case-insensitive fallback (some writers vary the case of part names).
        for (it = m_entries.constBegin(); it != m_entries.constEnd(); ++it)
            if (it.key().compare(name, Qt::CaseInsensitive) == 0) break;
        if (it == m_entries.constEnd()) return QByteArray();
    }
    const Entry &e = it.value();
    int p = int(e.offset);
    if (p + 30 > m_data.size() || rd32(m_data, p) != 0x04034b50u) return QByteArray();
    int start = p + 30 + rd16(m_data, p + 26) + rd16(m_data, p + 28);
    QByteArray comp = m_data.mid(start, int(e.compSize));
    if (e.method == 0) {
        if (ok) *ok = true;
        return comp;
    }
    if (e.method == 8) {
        QByteArray out;
        if (inflate(comp, out, int(e.size))) {
            if (ok) *ok = true;
            return out;
        }
    }
    return QByteArray();
}

void Writer::add(const QString &name, const QByteArray &data)
{
    File f;
    f.name = name;
    f.data = data;
    m_files << f;
}

QByteArray Writer::finish() const
{
    QByteArray out, central;
    QDateTime now = QDateTime::currentDateTime();
    quint16 dosTime = quint16((now.time().hour() << 11) | (now.time().minute() << 5) | (now.time().second() / 2));
    quint16 dosDate = quint16(((now.date().year() - 1980) << 9) | (now.date().month() << 5) | now.date().day());
    foreach (const File &f, m_files) {
        QByteArray name = f.name.toUtf8();
        quint32 crc = crc32(f.data);
        quint32 offset = quint32(out.size());
        wr32(out, 0x04034b50u); wr16(out, 20); wr16(out, 0x0800); wr16(out, 0);
        wr16(out, dosTime); wr16(out, dosDate); wr32(out, crc);
        wr32(out, quint32(f.data.size())); wr32(out, quint32(f.data.size()));
        wr16(out, quint16(name.size())); wr16(out, 0);
        out.append(name);
        out.append(f.data);

        wr32(central, 0x02014b50u); wr16(central, 20); wr16(central, 20); wr16(central, 0x0800); wr16(central, 0);
        wr16(central, dosTime); wr16(central, dosDate); wr32(central, crc);
        wr32(central, quint32(f.data.size())); wr32(central, quint32(f.data.size()));
        wr16(central, quint16(name.size())); wr16(central, 0); wr16(central, 0); wr16(central, 0); wr16(central, 0);
        wr32(central, 0); wr32(central, offset);
        central.append(name);
    }
    quint32 cdOffset = quint32(out.size());
    out.append(central);
    wr32(out, 0x06054b50u); wr16(out, 0); wr16(out, 0);
    wr16(out, quint16(m_files.size())); wr16(out, quint16(m_files.size()));
    wr32(out, quint32(central.size())); wr32(out, cdOffset); wr16(out, 0);
    return out;
}

bool Writer::save(const QString &path) const
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(finish());
    return f.commit();
}

} // namespace Zip
