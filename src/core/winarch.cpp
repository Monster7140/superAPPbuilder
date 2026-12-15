#include "winarch.h"

#include <QFile>
#include <QSysInfo>

namespace WinArch {

static quint32 le32(const QByteArray &b, int at)
{
    return quint32(quint8(b[at])) | (quint32(quint8(b[at + 1])) << 8) | (quint32(quint8(b[at + 2])) << 16) | (quint32(quint8(b[at + 3])) << 24);
}

Machine programMachine(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return Unknown;
    const QByteArray dos = f.read(64);
    if (dos.size() < 64 || dos[0] != 'M' || dos[1] != 'Z') return Unknown;
    const quint32 peAt = le32(dos, 0x3c);
    if (peAt > 1024 * 1024 || !f.seek(peAt)) return Unknown;
    const QByteArray pe = f.read(6);
    if (pe.size() < 6 || pe[0] != 'P' || pe[1] != 'E' || pe[2] != 0 || pe[3] != 0) return Unknown;
    const quint16 m = quint16(quint8(pe[4]) | (quint8(pe[5]) << 8));
    switch (m) {
    case X86: return X86;
    case X64: return X64;
    case Arm64: return Arm64;
    case Arm: return Arm;
    default: return Unknown;
    }
}

QString osArchitecture()
{
    const QByteArray fake = qgetenv("SGAB_FAKE_OS_ARCH");
    if (!fake.isEmpty()) return QString::fromLatin1(fake).trimmed().toLower();
    // the OS (native) architecture, also from a 32-bit process on 64-bit Windows (WOW64)
    return QSysInfo::currentCpuArchitecture().toLower();
}

bool osIs64Bit()
{
    return osArchitecture().contains(QLatin1String("64"));
}

bool canRun(const QString &path)
{
    switch (programMachine(path)) {
    case X86: return true;   // 32-bit programs run on every Windows (ARM64 Windows emulates them too)
    case X64: return osIs64Bit();   // x64 Windows, or ARM64 Windows 11 (x64 emulation)
    case Arm64: return osArchitecture().contains(QLatin1String("arm64"));
    case Arm: return osArchitecture().startsWith(QLatin1String("arm"));
    default: return true;
    }
}

QString thisProgramBits()
{
    return QSysInfo::WordSize == 64 ? QStringLiteral("64-bit") : QStringLiteral("32-bit");
}

}
