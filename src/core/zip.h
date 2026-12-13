#pragma once
// Minimal, dependency-free ZIP support (read: stored + deflate, write: stored).
// Enough for .xlsx workbooks; avoids requiring zlib headers on any platform.
#include <QByteArray>
#include <QMap>
#include <QString>
#include <QStringList>

namespace Zip {

// Raw DEFLATE (RFC 1951) decoder. Returns false on corrupt input.
bool inflate(const QByteArray &compressed, QByteArray &out, int expectedSize = -1);
quint32 crc32(const QByteArray &data);

class Reader {
public:
    bool open(const QString &path);
    bool setData(const QByteArray &data);
    QStringList entries() const { return m_order; }
    bool contains(const QString &name) const { return m_entries.contains(name); }
    QByteArray read(const QString &name, bool *ok = 0) const;
    QString errorString() const { return m_error; }

private:
    struct Entry { quint16 method; quint32 compSize; quint32 size; quint32 offset; };
    QByteArray m_data;
    QMap<QString, Entry> m_entries;
    QStringList m_order;
    QString m_error;
};

class Writer {
public:
    void add(const QString &name, const QByteArray &data);
    QByteArray finish() const;
    bool save(const QString &path) const;

private:
    struct File { QString name; QByteArray data; };
    QList<File> m_files;
};

} // namespace Zip
