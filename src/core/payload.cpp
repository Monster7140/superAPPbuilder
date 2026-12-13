#include "payload.h"
#include "zip.h"

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace Payload {

static const char kMagic[9] = "SGABPAY1";

QByteArray pack(const Project &project, const QByteArray &database)
{
    Zip::Writer w;
    Project p = project;
    p.database = QStringLiteral("data.db");
    w.add(QStringLiteral("project.sgab"), p.toBytes());
    if (!database.isEmpty()) w.add(QStringLiteral("data.db"), database);
    return w.finish();
}

bool unpack(const QByteArray &payload, Content &out, QString *error)
{
    Zip::Reader r;
    if (!r.setData(payload)) { if (error) *error = r.errorString(); return false; }
    bool ok = false;
    QByteArray proj = r.read(QStringLiteral("project.sgab"), &ok);
    if (!ok || !Project::fromBytes(proj, out.project, error)) return false;
    out.database = r.read(QStringLiteral("data.db"));
    out.valid = true;
    return true;
}

bool appendToExecutable(const QString &playerPath, const QString &outPath, const Project &project,
                        const QString &databasePath, QString *error)
{
    QFile player(playerPath);
    if (!player.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Runtime player not found: %1").arg(playerPath);
        return false;
    }
    QByteArray exe = player.readAll();
    // If the player already carries a payload (re-export of an exported app), strip it.
    if (exe.size() > 16 && exe.right(8) == QByteArray(kMagic, 8)) {
        qint64 len = 0;
        memcpy(&len, exe.constData() + exe.size() - 16, 8);
        if (len > 0 && len < exe.size()) exe.chop(int(len) + 16);
    }
    QByteArray db;
    if (!databasePath.isEmpty() && databasePath != QLatin1String(":memory:")) {
        QFile f(databasePath);
        if (f.open(QIODevice::ReadOnly)) db = f.readAll();
    }
    QByteArray payload = pack(project, db);
    qint64 len = payload.size();
    QSaveFile out(outPath);
    if (!out.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("Cannot write %1: %2").arg(outPath, out.errorString());
        return false;
    }
    out.write(exe);
    out.write(payload);
    out.write(reinterpret_cast<const char *>(&len), 8);
    out.write(kMagic, 8);
    if (!out.commit()) {
        if (error) *error = out.errorString();
        return false;
    }
    QFile::setPermissions(outPath, QFile::permissions(outPath) | QFile::ExeOwner | QFile::ExeGroup | QFile::ExeOther);
    return true;
}

bool readFromExecutable(const QString &exePath, Content &out, QString *error)
{
    QFile f(exePath);
    if (!f.open(QIODevice::ReadOnly)) { if (error) *error = f.errorString(); return false; }
    const qint64 size = f.size();
    if (size < 16) return false;
    f.seek(size - 16);
    QByteArray tail = f.read(16);
    if (tail.mid(8, 8) != QByteArray(kMagic, 8)) return false;
    qint64 len = 0;
    memcpy(&len, tail.constData(), 8);
    if (len <= 0 || len > size - 16) { if (error) *error = QStringLiteral("Corrupt payload"); return false; }
    f.seek(size - 16 - len);
    return unpack(f.read(len), out, error);
}

} // namespace Payload
