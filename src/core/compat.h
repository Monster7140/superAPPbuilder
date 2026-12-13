#pragma once
// Helpers that compile warning-free on Qt 5.7 ... 5.15.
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
