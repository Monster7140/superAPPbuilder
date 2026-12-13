#include "onefile.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace OneFile {

static const char kMagic[8] = {'S', 'G', 'A', 'B', '1', 'E', 'X', 'E'};

static void put32(QByteArray &b, quint32 v)
{
    for (int i = 0; i < 4; ++i) b.append(char((v >> (8 * i)) & 0xFF));
}
static void put64(QByteArray &b, quint64 v)
{
    put32(b, quint32(v & 0xFFFFFFFFu));
    put32(b, quint32(v >> 32));
}
static void putStr(QByteArray &b, const QString &s)
{
    QByteArray u = s.toUtf8();
    put32(b, quint32(u.size()));
    b.append(u);
}
static quint32 get32(const char *p)
{
    const uchar *u = reinterpret_cast<const uchar *>(p);
    return quint32(u[0]) | (quint32(u[1]) << 8) | (quint32(u[2]) << 16) | (quint32(u[3]) << 24);
}
static quint64 get64(const char *p) { return quint64(get32(p)) | (quint64(get32(p + 4)) << 32); }

void addDirectory(QList<Entry> &entries, const QString &dir, const QString &prefix)
{
    QDirIterator it(dir, QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden, QDirIterator::Subdirectories);
    QStringList files;
    while (it.hasNext()) files << it.next();
    files.sort();
    foreach (const QString &f, files) {
        Entry e;
        e.path = prefix + QDir(dir).relativeFilePath(f);
        e.source = f;
        if (QFileInfo(f).isExecutable() && !f.endsWith(QLatin1String(".dll"), Qt::CaseInsensitive)) e.flags |= Executable;
        entries << e;
    }
}

bool build(const QString &launcherPath, const QString &outPath, const QString &appName, const QList<Entry> &entries, QString *stamp,
           QString *error)
{
    QFile launcher(launcherPath);
    if (!launcher.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("The single-file launcher was not found: %1").arg(QDir::toNativeSeparators(launcherPath));
        return false;
    }
    QByteArray head = launcher.readAll();
    int mains = 0;
    foreach (const Entry &e, entries) if (e.flags & MainProgram) ++mains;
    if (mains != 1) {
        if (error) *error = QStringLiteral("A single-file bundle needs exactly one main program.");
        return false;
    }

    QSaveFile out(outPath);
    if (!out.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("Cannot write %1: %2").arg(QDir::toNativeSeparators(outPath), out.errorString());
        return false;
    }
    out.write(head);
    const quint64 bundleStart = quint64(head.size());
    quint64 pos = 0;
    QCryptographicHash hash(QCryptographicHash::Md5);
    QByteArray table;
    foreach (const Entry &e, entries) {
        QByteArray raw = e.data;
        if (!e.source.isEmpty()) {
            QFile f(e.source);
            if (!f.open(QIODevice::ReadOnly)) {
                if (error) *error = QStringLiteral("Cannot read %1").arg(QDir::toNativeSeparators(e.source));
                out.cancelWriting();
                return false;
            }
            raw = f.readAll();
        }
        QByteArray comp = qCompress(raw, 9);
        if (out.write(comp) != comp.size()) {
            if (error) *error = QStringLiteral("Cannot write %1: %2").arg(QDir::toNativeSeparators(outPath), out.errorString());
            out.cancelWriting();
            return false;
        }
        QString path = QDir::fromNativeSeparators(e.path);
        hash.addData(path.toUtf8());
        hash.addData(comp);
        putStr(table, path);
        put64(table, pos);
        put64(table, quint64(comp.size()));
        put64(table, quint64(raw.size()));
        put32(table, e.flags);
        pos += quint64(comp.size());
    }
    const QString st = QString::fromLatin1(hash.result().toHex().left(16));
    if (stamp) *stamp = st;
    QByteArray index;
    put32(index, 1);
    putStr(index, appName);
    putStr(index, st);
    put32(index, quint32(entries.size()));
    index.append(table);
    out.write(index);
    QByteArray trailer;
    put64(trailer, bundleStart);
    put64(trailer, pos);
    put64(trailer, quint64(index.size()));
    trailer.append(kMagic, 8);
    out.write(trailer);
    if (!out.commit()) {
        if (error) *error = QStringLiteral("Cannot write %1: %2").arg(QDir::toNativeSeparators(outPath), out.errorString());
        return false;
    }
    QFile::setPermissions(outPath, QFile::permissions(outPath) | QFile::ExeOwner | QFile::ExeGroup | QFile::ExeOther);
    return true;
}

bool read(const QString &path, QString *appName, QList<Entry> *entries, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { if (error) *error = f.errorString(); return false; }
    QByteArray all = f.readAll();
    if (all.size() < 32 || memcmp(all.constData() + all.size() - 8, kMagic, 8) != 0) {
        if (error) *error = QStringLiteral("not a single-file app");
        return false;
    }
    const char *t = all.constData() + all.size() - 32;
    quint64 start = get64(t), indexOff = get64(t + 8), indexSize = get64(t + 16);
    if (start + indexOff + indexSize + 32 != quint64(all.size())) { if (error) *error = QStringLiteral("damaged bundle"); return false; }
    const char *p = all.constData() + start + indexOff;
    const char *end = p + indexSize;
    auto str = [&]() -> QString {
        quint32 n = get32(p);
        p += 4;
        QString s = QString::fromUtf8(p, int(n));
        p += n;
        return s;
    };
    if (get32(p) != 1) { if (error) *error = QStringLiteral("unknown bundle version"); return false; }
    p += 4;
    QString name = str();
    str();   // stamp
    quint32 count = get32(p);
    p += 4;
    for (quint32 i = 0; i < count && p < end; ++i) {
        Entry e;
        e.path = str();
        quint64 off = get64(p), csize = get64(p + 8);
        e.flags = get32(p + 24);
        p += 28;
        e.data = qUncompress(QByteArray::fromRawData(all.constData() + start + off, int(csize)));
        if (entries) *entries << e;
    }
    if (appName) *appName = name;
    return true;
}

} // namespace OneFile
