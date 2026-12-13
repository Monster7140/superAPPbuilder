#pragma once
// Helpers that compile warning-free on Qt 5.7 ... 5.15.
#include <QCoreApplication>
#include <QFontMetrics>
#include <QString>
#include <QtGlobal>

inline int sgabTextWidth(const QFontMetrics &fm, const QString &s)
{
#if QT_VERSION >= QT_VERSION_CHECK(5, 11, 0)
    return fm.horizontalAdvance(s);
#else
    return fm.width(s);
#endif
}

#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
#define SGAB_SKIP_EMPTY Qt::SkipEmptyParts
#else
#define SGAB_SKIP_EMPTY QString::SkipEmptyParts
#endif

// Folder of the program the user started. For a single-file app this is the folder of the
// one .exe (set by the launcher), not the cache folder the app was unpacked to, so relative
// Excel paths and app.appDir() point next to the .exe the user sees.
inline QString sgabAppDir()
{
    QByteArray d = qgetenv("SGAB_APP_DIR");
    return d.isEmpty() ? QCoreApplication::applicationDirPath() : QString::fromLocal8Bit(d);
}
