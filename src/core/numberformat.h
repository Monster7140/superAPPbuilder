#pragma once
// Excel-style number formats ("#,##0.00", "$#,##0;[Red]-$#,##0", "0.0%", "dd mmm yyyy") used by the
// Data Grid, the Spreadsheet widget and the TEXT() formula, plus the parser for typed cell values.
#include <QColor>
#include <QString>
#include <QVariant>

namespace NumberFormat {

// Formats a value. color receives the [Red] style colour of the section that was used, if any.
QString format(const QVariant &value, const QString &pattern, QColor *color = 0);
// Friendly names: currency, integer, thousands, decimal, percent, date, datetime, time, month.
QString resolve(const QString &nameOrPattern);
bool isDatePattern(const QString &pattern);

// Dates kept as ISO text ("2024-05-31", "2024-05-31 14:00:00") or as QDate / QDateTime.
bool toDateTime(const QVariant &value, QDateTime *out);
// What a person types: "1,234.5", "$12", "45%", "(300)". Returns false when it is not a number.
bool parseNumber(const QString &text, double *out);
// "31.12.2024", "12/31/2024", "2024-12-31", "5 May 2024"... month first unless that is impossible.
bool parseDate(const QString &text, QDateTime *out);
// The plain text of a value without a format (no 1e+06, whole numbers without .0).
QString plain(const QVariant &value);
bool isNumber(const QVariant &value);

} // namespace NumberFormat
