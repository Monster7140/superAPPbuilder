#include "numberformat.h"

#include <QDateTime>
#include <QLocale>
#include <QRegExp>
#include <QStringList>
#include <QtMath>

namespace NumberFormat {

namespace {

QStringList sections(const QString &p)
{
    QStringList out;
    QString cur;
    bool quote = false;
    for (int i = 0; i < p.size(); ++i) {
        const QChar c = p.at(i);
        if (c == '\\' && !quote && i + 1 < p.size()) { cur += c; cur += p.at(++i); continue; }
        if (c == '"') quote = !quote;
        if (c == ';' && !quote) { out << cur; cur.clear(); continue; }
        cur += c;
    }
    out << cur;
    return out;
}

// [Red], [$€-407], [>100]: takes the leading brackets off a section
QString takeBrackets(QString s, QColor *color, QString *currency)
{
    static const QRegExp names(QStringLiteral("^(black|blue|cyan|green|magenta|red|white|yellow)$"), Qt::CaseInsensitive);
    int i = 0;
    while ((i = s.indexOf('[', i)) >= 0) {
        const int e = s.indexOf(']', i);
        if (e < 0) break;
        const QString in = s.mid(i + 1, e - i - 1);
        const QString low = in.toLower();
        if (low == QLatin1String("h") || low == QLatin1String("hh") || low == QLatin1String("m") || low == QLatin1String("mm")) { i = e + 1; continue; }
        QString put;
        if (QRegExp(names).exactMatch(in)) {
            if (color) *color = low == QLatin1String("green") ? QColor(0x1C, 0x8C, 0x4C) : low == QLatin1String("red") ? QColor(0xC8, 0x37, 0x2D) : QColor(low);
        } else if (in.startsWith('$')) {
            put = in.mid(1).section('-', 0, 0);
            if (currency) *currency = put;
            put = put.isEmpty() ? put : '"' + put + '"';
        }
        s = s.left(i) + put + s.mid(e + 1);
        i += put.size();
    }
    return s;
}

QString formatDate(const QDateTime &dt, const QString &p)
{
    QString out;
    const bool ampm = p.contains(QLatin1String("am/pm"), Qt::CaseInsensitive);
    const QLocale en(QLocale::English);
    bool afterHour = false;
    int i = 0;
    while (i < p.size()) {
        const QChar c = p.at(i).toLower();
        if (p.mid(i, 5).compare(QLatin1String("am/pm"), Qt::CaseInsensitive) == 0) { out += dt.time().hour() < 12 ? "AM" : "PM"; i += 5; continue; }
        if (c == '"') { const int e = p.indexOf('"', i + 1); out += p.mid(i + 1, (e < 0 ? p.size() : e) - i - 1); i = e < 0 ? p.size() : e + 1; continue; }
        if (c == '\\' && i + 1 < p.size()) { out += p.at(i + 1); i += 2; continue; }
        if (!QStringLiteral("dmyhs").contains(c)) { out += p.at(i++); continue; }
        int n = 0;
        while (i < p.size() && p.at(i).toLower() == c) { ++n; ++i; }
        if (c == 'y') out += n <= 2 ? dt.toString(QStringLiteral("yy")) : dt.toString(QStringLiteral("yyyy"));
        else if (c == 'd') out += n == 1 ? QString::number(dt.date().day()) : n == 2 ? dt.toString(QStringLiteral("dd"))
                                 : en.dayName(dt.date().dayOfWeek(), n == 3 ? QLocale::ShortFormat : QLocale::LongFormat);
        else if (c == 'h') { int h = dt.time().hour(); if (ampm) h = h % 12 == 0 ? 12 : h % 12; out += QString::number(h).rightJustified(n >= 2 ? 2 : 1, '0'); afterHour = true; }
        else if (c == 's') out += QString::number(dt.time().second()).rightJustified(n >= 2 ? 2 : 1, '0');
        else {
            // m is minutes after an hour or right before seconds, months otherwise
            int k = i;
            while (k < p.size() && !p.at(k).isLetter()) ++k;
            const bool minutes = n <= 2 && (afterHour || (k < p.size() && p.at(k).toLower() == 's'));
            if (minutes) { out += QString::number(dt.time().minute()).rightJustified(n >= 2 ? 2 : 1, '0'); afterHour = false; }
            else out += n == 1 ? QString::number(dt.date().month()) : n == 2 ? dt.toString(QStringLiteral("MM"))
                             : en.monthName(dt.date().month(), n == 3 ? QLocale::ShortFormat : QLocale::LongFormat);
        }
    }
    return out;
}

QString formatNumber(double v, const QString &sec, bool sign)
{
    // split into prefix, digits and suffix; literals may stand anywhere outside the digits
    QString prefix, digits, suffix;
    int percent = 0;
    bool seen = false, ended = false;
    QString exponent;
    for (int i = 0; i < sec.size(); ++i) {
        const QChar c = sec.at(i);
        QString lit;
        if (c == '"') { const int e = sec.indexOf('"', i + 1); lit = sec.mid(i + 1, (e < 0 ? sec.size() : e) - i - 1); i = e < 0 ? sec.size() : e; }
        else if (c == '\\') { if (++i < sec.size()) lit = sec.at(i); }
        else if (c == '_') { ++i; lit = QStringLiteral(" "); }
        else if (c == '*') { ++i; continue; }
        else if (c == '0' || c == '#' || c == '?' || ((c == '.' || c == ',') && (seen || c == '.') && !ended)) { digits += c == '?' ? QChar('#') : c; seen = true; continue; }
        else if ((c == 'E' || c == 'e') && seen && i + 1 < sec.size() && (sec.at(i + 1) == '+' || sec.at(i + 1) == '-')) {
            i += 2;
            int n = 0;
            while (i < sec.size() && sec.at(i) == '0') { ++n; ++i; }
            --i;
            exponent = QString(n, '0');
            continue;
        }
        else { if (c == '%') ++percent; lit = c; }
        if (seen) { ended = true; suffix += lit; } else prefix += lit;
    }
    if (!seen) return (sign && v < 0 ? QStringLiteral("-") : QString()) + prefix + suffix;
    for (int i = 0; i < percent; ++i) v *= 100;
    int scale = 0;
    while (digits.endsWith(',')) { digits.chop(1); ++scale; }
    for (int i = 0; i < scale; ++i) v /= 1000;
    const QString ip = digits.section('.', 0, 0), dp = digits.contains('.') ? digits.section('.', 1) : QString();
    const bool group = ip.contains(',');
    const int minInt = ip.count('0'), maxDec = dp.count('0') + dp.count('#'), minDec = dp.lastIndexOf('0') + 1;
    const bool neg = v < 0;
    double a = qAbs(v);
    int ex = 0;
    if (!exponent.isEmpty() && a > 0) { ex = qFloor(std::log10(a)); a /= qPow(10, ex); }
    // round half away from zero like Excel (1.005 -> 1.01), QString::number alone rounds the binary value
    const double p10 = qPow(10, maxDec);
    if (a * p10 < 1e15) a = std::floor(a * p10 + 0.5 + 1e-9 * qMax(1.0, qMin(a * p10, 1e5))) / p10;
    QString s = QString::number(a, 'f', maxDec);
    QString i1 = s.section('.', 0, 0), d1 = s.contains('.') ? s.section('.', 1) : QString();
    while (d1.size() > minDec && d1.endsWith('0')) d1.chop(1);
    if (minInt == 0 && i1 == QLatin1String("0")) i1.clear();
    i1 = i1.rightJustified(minInt, '0');
    if (group) for (int k = i1.size() - 3; k > 0; k -= 3) i1.insert(k, ',');
    QString out = i1 + (d1.isEmpty() ? QString() : '.' + d1);
    if (!exponent.isEmpty()) out += QStringLiteral("E%1%2").arg(ex < 0 ? '-' : '+').arg(QString::number(qAbs(ex)).rightJustified(exponent.size(), '0'));
    const bool zero = a == 0;
    return (sign && neg && !zero ? QStringLiteral("-") : QString()) + prefix + out + suffix;
}

} // namespace

QString resolve(const QString &n)
{
    const QString l = n.trimmed().toLower();
    if (l.isEmpty() || l == QLatin1String("general")) return QString();
    if (l == QLatin1String("currency")) return QStringLiteral("$#,##0.00");
    if (l == QLatin1String("accounting")) return QStringLiteral("$#,##0.00;[Red]($#,##0.00)");
    if (l == QLatin1String("integer")) return QStringLiteral("0");
    if (l == QLatin1String("thousands") || l == QLatin1String("number")) return QStringLiteral("#,##0");
    if (l == QLatin1String("decimal")) return QStringLiteral("#,##0.00");
    if (l == QLatin1String("percent")) return QStringLiteral("0.0%");
    if (l == QLatin1String("date")) return QStringLiteral("yyyy-mm-dd");
    if (l == QLatin1String("datetime")) return QStringLiteral("yyyy-mm-dd hh:mm");
    if (l == QLatin1String("time")) return QStringLiteral("hh:mm");
    if (l == QLatin1String("month")) return QStringLiteral("mmm yyyy");
    if (l == QLatin1String("text")) return QStringLiteral("@");
    return n.trimmed();
}

bool isDatePattern(const QString &pattern)
{
    QString p = takeBrackets(sections(pattern).value(0), 0, 0);
    p.remove(QRegExp(QStringLiteral("\"[^\"]*\"")));
    p.remove(QRegExp(QStringLiteral("\\\\.")));
    return !p.contains('0') && !p.contains('#') && p.contains(QRegExp(QStringLiteral("[dmyhs]"), Qt::CaseInsensitive));
}

bool isNumber(const QVariant &v)
{
    switch (int(v.type())) {
    case QVariant::Int: case QVariant::UInt: case QVariant::LongLong: case QVariant::ULongLong: case QVariant::Double: return !v.isNull();
    default: return false;
    }
}

bool toDateTime(const QVariant &v, QDateTime *out)
{
    QDateTime dt;
    if (v.type() == QVariant::DateTime) dt = v.toDateTime();
    else if (v.type() == QVariant::Date) dt = QDateTime(v.toDate(), QTime(0, 0));
    else if (v.type() == QVariant::String) {
        const QString s = v.toString().trimmed();
        if (s.size() < 8 || s.size() > 30 || !s.at(0).isDigit() || !s.contains('-')) return false;
        if (s.size() == 10) dt = QDateTime(QDate::fromString(s, Qt::ISODate), QTime(0, 0));
        else {
            dt = QDateTime::fromString(QString(s).replace(' ', 'T'), Qt::ISODate);
            if (!dt.isValid()) dt = QDateTime::fromString(s, QStringLiteral("yyyy-MM-dd HH:mm"));
        }
        if (dt.isValid() && !dt.date().isValid()) return false;
    }
    if (!dt.isValid()) return false;
    if (out) *out = dt;
    return true;
}

QString plain(const QVariant &v)
{
    if (!v.isValid() || v.isNull()) return QString();
    if (v.type() == QVariant::Date) return v.toDate().toString(Qt::ISODate);
    if (v.type() == QVariant::DateTime) {
        const QDateTime dt = v.toDateTime();
        return dt.time() == QTime(0, 0) ? dt.date().toString(Qt::ISODate) : dt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    }
    if (v.type() == QVariant::Double) {
        const double d = v.toDouble();
        if (qIsNaN(d) || qIsInf(d)) return QStringLiteral("#NUM!");
        if (d == std::floor(d) && qAbs(d) < 1e15) return QString::number(qint64(d));
        return QString::number(d, 'g', 12);
    }
    if (v.type() == QVariant::Bool) return v.toBool() ? QStringLiteral("TRUE") : QStringLiteral("FALSE");
    return v.toString();
}

QString format(const QVariant &value, const QString &patternIn, QColor *color)
{
    const QString pattern = resolve(patternIn);
    if (pattern.isEmpty() || !value.isValid() || value.isNull()) return plain(value);
    QStringList s = sections(pattern);
    if (isDatePattern(pattern)) {
        QDateTime dt;
        if (isNumber(value)) dt = QDateTime(QDate(1899, 12, 30).addDays(qint64(std::floor(value.toDouble()))), QTime(0, 0))
                                      .addMSecs(qRound64((value.toDouble() - std::floor(value.toDouble())) * 86400000.0));
        else if (!toDateTime(value, &dt)) return plain(value);
        return formatDate(dt, takeBrackets(s.at(0), color, 0));
    }
    if (!isNumber(value)) {
        QString t = plain(value);
        const QString sec = s.size() >= 4 ? s.at(3) : s.size() == 1 && s.at(0).contains('@') ? s.at(0) : QString();
        if (sec.isEmpty()) return t;
        return takeBrackets(sec, color, 0).remove('"').replace('@', t);
    }
    if (s.size() == 1 && s.at(0).contains('@')) return takeBrackets(s.at(0), color, 0).remove('"').replace('@', plain(value));
    const double v = value.toDouble();
    if (v < 0 && s.size() >= 2) return formatNumber(-v, takeBrackets(s.at(1), color, 0), false);
    if (v == 0 && s.size() >= 3) return formatNumber(v, takeBrackets(s.at(2), color, 0), false);
    return formatNumber(v, takeBrackets(s.at(0), color, 0), true);
}

bool parseNumber(const QString &text, double *out)
{
    QString s = text.trimmed();
    if (s.isEmpty()) return false;
    bool neg = false, percent = false;
    if (s.startsWith('(') && s.endsWith(')')) { neg = true; s = s.mid(1, s.size() - 2).trimmed(); }
    if (s.endsWith('%')) { percent = true; s.chop(1); s = s.trimmed(); }
    if (s.startsWith('-')) { neg = !neg; s = s.mid(1).trimmed(); }
    static const QString cur = QStringLiteral("$€£¥₹");
    if (!s.isEmpty() && cur.contains(s.at(0))) s = s.mid(1).trimmed();
    if (!s.isEmpty() && cur.contains(s.at(s.size() - 1))) { s.chop(1); s = s.trimmed(); }
    if (QRegExp(QStringLiteral("\\d{1,3}(,\\d{3})+(\\.\\d*)?")).exactMatch(s)) s.remove(',');
    if (!QRegExp(QStringLiteral("(\\d+\\.?\\d*|\\.\\d+)([eE][+-]?\\d+)?")).exactMatch(s)) return false;
    bool ok = false;
    double d = s.toDouble(&ok);
    if (!ok) return false;
    if (percent) d /= 100;
    if (out) *out = neg ? -d : d;
    return true;
}

bool parseDate(const QString &text, QDateTime *out)
{
    QString s = text.trimmed();
    if (toDateTime(s, out)) return true;
    QTime time(0, 0);
    QRegExp tm(QStringLiteral("\\s+(\\d{1,2}):(\\d{2})(:(\\d{2}))?$"));
    const int at = tm.indexIn(s);
    if (at > 0) { time = QTime(tm.cap(1).toInt(), tm.cap(2).toInt(), tm.cap(4).toInt()); s = s.left(at); if (!time.isValid()) return false; }
    QDate d;
    QRegExp num(QStringLiteral("(\\d{1,4})([./-])(\\d{1,2})\\2(\\d{1,4})"));
    if (num.exactMatch(s)) {
        int a = num.cap(1).toInt(), b = num.cap(3).toInt(), c = num.cap(4).toInt();
        if (num.cap(1).size() == 4) d = QDate(a, b, c);
        else {
            if (num.cap(4).size() <= 2) c += c < 50 ? 2000 : 1900;
            const bool dayFirst = num.cap(2) == QLatin1String(".") || a > 12;
            d = dayFirst ? QDate(c, b, a) : QDate(c, a, b);
        }
    } else {
        const QLocale en(QLocale::English);
        foreach (const QString &f, QStringList() << "d MMM yyyy" << "d MMMM yyyy" << "MMM d, yyyy" << "MMMM d, yyyy" << "MMM d yyyy" << "MMMM d yyyy" << "d-MMM-yyyy") {
            d = en.toDate(s, f);
            if (d.isValid()) break;
        }
    }
    if (!d.isValid()) return false;
    if (out) *out = QDateTime(d, time);
    return true;
}

} // namespace NumberFormat
