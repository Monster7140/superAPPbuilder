#include "analyzer.h"
#include "importer.h"

#include <QHash>
#include <QLocale>
#include <QSet>
#include <QtMath>
#include <algorithm>

QVariantMap ColumnStats::toMap() const
{
    QVariantMap m;
    m["name"] = name; m["type"] = declaredType; m["kind"] = kind;
    m["count"] = count; m["nulls"] = nulls; m["distinct"] = distinct;
    if (kind == QLatin1String("numeric")) {
        m["sum"] = sum; m["mean"] = mean; m["median"] = median; m["stddev"] = stddev;
        m["min"] = min; m["max"] = max; m["q1"] = q1; m["q3"] = q3; m["outliers"] = outliers;
    } else {
        m["min"] = minText; m["max"] = maxText;
    }
    QVariantList top;
    for (int i = 0; i < this->top.size(); ++i) {
        QVariantMap t;
        t["value"] = this->top.at(i).first;
        t["count"] = this->top.at(i).second;
        top << t;
    }
    m["top"] = top;
    return m;
}

QVariantMap Recommendation::toMap() const
{
    QVariantMap m;
    m["severity"] = severity; m["column"] = column; m["message"] = message;
    return m;
}

QVariantMap TableAnalysis::toMap() const
{
    QVariantMap m;
    m["table"] = table; m["rows"] = rows; m["duplicateRows"] = duplicateRows;
    QVariantList cols, recs, corr;
    foreach (const ColumnStats &c, columns) cols << c.toMap();
    foreach (const Recommendation &r, recommendations) recs << r.toMap();
    foreach (const Correlation &c, correlations) {
        QVariantMap cm;
        cm["a"] = c.a; cm["b"] = c.b; cm["r"] = c.r;
        corr << cm;
    }
    m["columns"] = cols; m["recommendations"] = recs; m["correlations"] = corr;
    m["insights"] = insights;
    return m;
}

namespace Analyzer {

QString htmlEscape(const QString &s)
{
    QString o = s;
    o.replace('&', "&amp;").replace('<', "&lt;").replace('>', "&gt;").replace('"', "&quot;");
    return o;
}

QString formatNumber(double v, int decimals)
{
    if (qIsNaN(v) || qIsInf(v)) return QStringLiteral("-");
    QLocale loc(QLocale::English);
    if (v == qFloor(v) && qAbs(v) < 1e15) return loc.toString(qint64(v));
    return loc.toString(v, 'f', decimals);
}

double percentile(QVector<double> sorted, double p)
{
    if (sorted.isEmpty()) return 0;
    double idx = p * (sorted.size() - 1);
    int lo = int(qFloor(idx)), hi = int(qCeil(idx));
    return sorted.at(lo) + (sorted.at(hi) - sorted.at(lo)) * (idx - lo);
}

double pearson(const QVector<double> &x, const QVector<double> &y)
{
    const int n = qMin(x.size(), y.size());
    if (n < 3) return 0;
    double mx = 0, my = 0;
    for (int i = 0; i < n; ++i) { mx += x[i]; my += y[i]; }
    mx /= n; my /= n;
    double sxy = 0, sxx = 0, syy = 0;
    for (int i = 0; i < n; ++i) {
        sxy += (x[i] - mx) * (y[i] - my);
        sxx += (x[i] - mx) * (x[i] - mx);
        syy += (y[i] - my) * (y[i] - my);
    }
    if (sxx <= 0 || syy <= 0) return 0;
    return sxy / qSqrt(sxx * syy);
}

static bool toDouble(const QVariant &v, double &d)
{
    if (v.isNull() || !v.isValid()) return false;
    switch (int(v.type())) {
    case QVariant::Int: case QVariant::LongLong: case QVariant::Double: case QVariant::UInt: case QVariant::ULongLong:
        d = v.toDouble();
        return true;
    default:
        return Importer::parseNumber(v.toString(), d);
    }
}

TableAnalysis analyze(Database &db, const QString &table)
{
    TableAnalysis a;
    a.table = table;
    QList<ColumnDef> defs = db.columns(table);
    QStringList cols;
    QList<ColumnDef> used;
    foreach (const ColumnDef &d, defs) {
        if (d.name == QLatin1String("_id")) continue;
        cols << Database::quoteIdent(d.name);
        used << d;
    }
    if (cols.isEmpty()) return a;
    QueryResult r = db.query(QStringLiteral("SELECT %1 FROM %2").arg(cols.join(", "), Database::quoteIdent(table)));
    a.rows = r.rows.size();

    // Duplicate rows
    QSet<QString> seenRows;
    foreach (const QVariantList &row, r.rows) {
        QStringList parts;
        foreach (const QVariant &v, row) parts << v.toString();
        QString key = parts.join(QChar(0x1F));
        if (seenRows.contains(key)) a.duplicateRows++;
        else seenRows.insert(key);
    }

    QVector<QVector<double> > numericValues(used.size());
    QVector<QVector<bool> > numericPresent(used.size());

    for (int c = 0; c < used.size(); ++c) {
        ColumnStats s;
        s.name = used.at(c).name;
        s.declaredType = used.at(c).type.toUpper();
        QHash<QString, int> freq;
        QVector<double> nums;
        int numericLike = 0, textValues = 0;
        QString minT, maxT;
        numericPresent[c].resize(r.rows.size());
        numericValues[c].resize(r.rows.size());
        for (int i = 0; i < r.rows.size(); ++i) {
            QVariant v = r.rows.at(i).at(c);
            if (v.isNull() || v.toString().trimmed().isEmpty()) { s.nulls++; continue; }
            s.count++;
            QString t = v.toString();
            freq[t]++;
            double d;
            bool isNum = toDouble(v, d);
            if (isNum) {
                nums << d;
                numericPresent[c][i] = true;
                numericValues[c][i] = d;
                if (v.type() == QVariant::String) ++numericLike;
            } else {
                ++textValues;
            }
            if (minT.isNull() || t < minT) minT = t;
            if (maxT.isNull() || t > maxT) maxT = t;
        }
        s.distinct = freq.size();
        s.numericAsText = (s.declaredType == QLatin1String("TEXT")) ? numericLike : 0;
        const bool dateType = s.declaredType.startsWith(QLatin1String("DATE"));
        if (s.count == 0) s.kind = QStringLiteral("empty");
        else if (dateType) s.kind = QStringLiteral("date");
        else if (textValues == 0 && s.declaredType != QLatin1String("TEXT")) s.kind = QStringLiteral("numeric");
        else s.kind = QStringLiteral("text");
        s.minText = minT;
        s.maxText = maxT;

        if (s.kind == QLatin1String("numeric") && !nums.isEmpty()) {
            std::sort(nums.begin(), nums.end());
            double sum = 0;
            foreach (double d, nums) sum += d;
            s.sum = sum;
            s.mean = sum / nums.size();
            double var = 0;
            foreach (double d, nums) var += (d - s.mean) * (d - s.mean);
            s.stddev = nums.size() > 1 ? qSqrt(var / (nums.size() - 1)) : 0;
            s.min = nums.first();
            s.max = nums.last();
            s.median = percentile(nums, 0.5);
            s.q1 = percentile(nums, 0.25);
            s.q3 = percentile(nums, 0.75);
            double iqr = s.q3 - s.q1;
            if (iqr > 0)
                foreach (double d, nums) if (d < s.q1 - 1.5 * iqr || d > s.q3 + 1.5 * iqr) s.outliers++;
        } else {
            for (int i = 0; i < numericPresent[c].size(); ++i) numericPresent[c][i] = false;
        }

        QList<QPair<int, QString> > sorted;
        for (QHash<QString, int>::const_iterator it = freq.constBegin(); it != freq.constEnd(); ++it) sorted << qMakePair(-it.value(), it.key());
        std::sort(sorted.begin(), sorted.end());
        for (int i = 0; i < sorted.size() && i < 5; ++i) s.top << qMakePair(sorted.at(i).second, -sorted.at(i).first);
        a.columns << s;
    }

    // Correlations between numeric columns
    for (int i = 0; i < a.columns.size(); ++i) {
        if (a.columns.at(i).kind != QLatin1String("numeric")) continue;
        for (int j = i + 1; j < a.columns.size(); ++j) {
            if (a.columns.at(j).kind != QLatin1String("numeric")) continue;
            QVector<double> x, y;
            for (int k = 0; k < r.rows.size(); ++k)
                if (numericPresent[i][k] && numericPresent[j][k]) { x << numericValues[i][k]; y << numericValues[j][k]; }
            double rr = pearson(x, y);
            if (qAbs(rr) >= 0.5) {
                Correlation cr;
                cr.a = a.columns.at(i).name; cr.b = a.columns.at(j).name; cr.r = rr;
                a.correlations << cr;
            }
        }
    }

    // Recommendations + insights
    QLocale loc(QLocale::English);
    if (a.rows == 0) {
        Recommendation rec;
        rec.severity = "high";
        rec.message = QStringLiteral("The table is empty. Import data or check the header-row setting used during import.");
        a.recommendations << rec;
    }
    if (a.duplicateRows > 0) {
        Recommendation rec;
        rec.severity = a.duplicateRows * 20 > a.rows ? "high" : "medium";
        rec.message = QStringLiteral("%1 duplicate row(s) found. Remove them with: DELETE FROM \"%2\" WHERE _id NOT IN (SELECT MIN(_id) FROM \"%2\" GROUP BY %3);")
                          .arg(a.duplicateRows).arg(table).arg(cols.join(", "));
        a.recommendations << rec;
    }
    bool hasKey = false;
    foreach (const ColumnStats &s, a.columns) {
        if (a.rows > 0 && s.count == a.rows && s.distinct == a.rows) hasKey = true;
        double nullPct = a.rows > 0 ? 100.0 * s.nulls / a.rows : 0;
        if (s.kind == QLatin1String("empty") && a.rows > 0) {
            Recommendation rec; rec.severity = "medium"; rec.column = s.name;
            rec.message = QStringLiteral("Column is completely empty; consider removing it.");
            a.recommendations << rec;
            continue;
        }
        if (nullPct >= 30) {
            Recommendation rec; rec.severity = nullPct >= 60 ? "high" : "medium"; rec.column = s.name;
            rec.message = QStringLiteral("%1% of values are missing. Fill them in, set a default, or exclude the column from totals.").arg(loc.toString(nullPct, 'f', 1));
            a.recommendations << rec;
        } else if (s.nulls > 0) {
            Recommendation rec; rec.severity = "info"; rec.column = s.name;
            rec.message = QStringLiteral("%1 missing value(s).").arg(s.nulls);
            a.recommendations << rec;
        }
        if (s.distinct == 1 && a.rows > 1) {
            Recommendation rec; rec.severity = "info"; rec.column = s.name;
            rec.message = QStringLiteral("Every row has the same value ('%1'); the column adds no information.").arg(s.top.isEmpty() ? QString() : s.top.first().first);
            a.recommendations << rec;
        }
        if (s.numericAsText > 0 && s.numericAsText * 10 >= s.count * 8) {
            Recommendation rec; rec.severity = "medium"; rec.column = s.name;
            rec.message = QStringLiteral("Mostly numbers stored as text (%1 of %2). Clean the non-numeric entries so sums and averages work.").arg(s.numericAsText).arg(s.count);
            a.recommendations << rec;
        }
        if (s.kind == QLatin1String("numeric")) {
            if (s.outliers > 0) {
                Recommendation rec; rec.severity = s.outliers * 20 > s.count ? "medium" : "info"; rec.column = s.name;
                rec.message = QStringLiteral("%1 outlier(s) outside [%2, %3] (1.5 x IQR). Verify them for data-entry errors.")
                                  .arg(s.outliers).arg(formatNumber(s.q1 - 1.5 * (s.q3 - s.q1))).arg(formatNumber(s.q3 + 1.5 * (s.q3 - s.q1)));
                a.recommendations << rec;
            }
            if (s.min < 0 && s.mean > 0 && s.count > 5) {
                Recommendation rec; rec.severity = "info"; rec.column = s.name;
                rec.message = QStringLiteral("Contains negative values (min %1) while the average is positive; check for returns, refunds or sign errors.").arg(formatNumber(s.min));
                a.recommendations << rec;
            }
            a.insights << QStringLiteral("%1: total %2, average %3, median %4, range %5 to %6.")
                              .arg(s.name, formatNumber(s.sum), formatNumber(s.mean), formatNumber(s.median), formatNumber(s.min), formatNumber(s.max));
            if (s.mean != 0 && s.stddev / qAbs(s.mean) > 1.0)
                a.insights << QStringLiteral("%1 varies a lot (coefficient of variation %2%).").arg(s.name, loc.toString(100 * s.stddev / qAbs(s.mean), 'f', 0));
        } else if (s.kind == QLatin1String("text") && !s.top.isEmpty() && s.count > 0) {
            if (s.distinct > 1 && s.distinct <= 50) {
                double share = 100.0 * s.top.first().second / s.count;
                a.insights << QStringLiteral("%1 has %2 categories; the most common is '%3' (%4% of rows).")
                                  .arg(s.name).arg(s.distinct).arg(s.top.first().first).arg(loc.toString(share, 'f', 1));
                if (share >= 80) {
                    Recommendation rec; rec.severity = "info"; rec.column = s.name;
                    rec.message = QStringLiteral("One category dominates (%1%). Results grouped by this column will be skewed.").arg(loc.toString(share, 'f', 0));
                    a.recommendations << rec;
                }
            }
        } else if (s.kind == QLatin1String("date")) {
            a.insights << QStringLiteral("%1 spans %2 to %3.").arg(s.name, s.minText, s.maxText);
        }
    }
    // Inconsistent casing/whitespace among categories (e.g. "North", "north ", "NORTH")
    for (int c = 0; c < a.columns.size(); ++c) {
        const ColumnStats &s = a.columns.at(c);
        if (s.kind != QLatin1String("text") || s.distinct > 500) continue;
        QHash<QString, QSet<QString> > groups;
        foreach (const QVariantList &row, r.rows) {
            QString v = row.at(c).toString();
            if (v.isEmpty()) continue;
            groups[v.trimmed().toLower()].insert(v);
        }
        int inconsistent = 0;
        QString example;
        for (QHash<QString, QSet<QString> >::const_iterator it = groups.constBegin(); it != groups.constEnd(); ++it)
            if (it.value().size() > 1) { ++inconsistent; if (example.isEmpty()) example = QStringList(it.value().values()).join("', '"); }
        if (inconsistent > 0) {
            Recommendation rec; rec.severity = "medium"; rec.column = s.name;
            rec.message = QStringLiteral("%1 value(s) differ only by case/spaces (e.g. '%2'). Normalize with UPDATE ... SET %3 = TRIM(%3).")
                              .arg(inconsistent).arg(example).arg(Database::quoteIdent(s.name));
            a.recommendations << rec;
        }
    }
    if (!hasKey && a.rows > 1) {
        Recommendation rec; rec.severity = "info";
        rec.message = QStringLiteral("No column uniquely identifies rows. Use the built-in _id column for lookups and edits.");
        a.recommendations << rec;
    }
    foreach (const Correlation &cr, a.correlations)
        a.insights << QStringLiteral("%1 and %2 are %3 correlated (r = %4).")
                          .arg(cr.a, cr.b, cr.r > 0 ? QStringLiteral("positively") : QStringLiteral("negatively"), loc.toString(cr.r, 'f', 2));
    if (a.recommendations.isEmpty()) {
        Recommendation rec; rec.severity = "info";
        rec.message = QStringLiteral("No data-quality problems detected.");
        a.recommendations << rec;
    }
    return a;
}

QString htmlForTable(const TableAnalysis &a)
{
    QString h;
    h += QStringLiteral("<h2>Table: %1</h2>").arg(htmlEscape(a.table));
    h += QStringLiteral("<p><b>%1</b> rows, <b>%2</b> columns, <b>%3</b> duplicate rows.</p>")
             .arg(a.rows).arg(a.columns.size()).arg(a.duplicateRows);
    h += QStringLiteral("<table class='grid'><tr><th>Column</th><th>Type</th><th>Filled</th><th>Missing</th><th>Distinct</th>"
                        "<th>Min</th><th>Max</th><th>Mean</th><th>Median</th><th>Std dev</th><th>Sum</th></tr>");
    foreach (const ColumnStats &s, a.columns) {
        bool num = s.kind == QLatin1String("numeric");
        h += QStringLiteral("<tr><td><b>%1</b></td><td>%2</td><td>%3</td><td>%4</td><td>%5</td><td>%6</td><td>%7</td><td>%8</td><td>%9</td><td>%10</td><td>%11</td></tr>")
                 .arg(htmlEscape(s.name), htmlEscape(s.kind), QString::number(s.count), QString::number(s.nulls), QString::number(s.distinct),
                      htmlEscape(num ? formatNumber(s.min) : s.minText.left(30)), htmlEscape(num ? formatNumber(s.max) : s.maxText.left(30)),
                      num ? formatNumber(s.mean) : QStringLiteral("-"), num ? formatNumber(s.median) : QStringLiteral("-"))
                 .arg(num ? formatNumber(s.stddev) : QStringLiteral("-"), num ? formatNumber(s.sum) : QStringLiteral("-"));
    }
    h += QStringLiteral("</table>");
    if (!a.insights.isEmpty()) {
        h += QStringLiteral("<h3>Key findings</h3><ul>");
        foreach (const QString &i, a.insights) h += QStringLiteral("<li>%1</li>").arg(htmlEscape(i));
        h += QStringLiteral("</ul>");
    }
    h += QStringLiteral("<h3>Recommendations</h3><table class='grid'><tr><th>Priority</th><th>Column</th><th>Recommendation</th></tr>");
    foreach (const Recommendation &r, a.recommendations) {
        QString color = r.severity == QLatin1String("high") ? "#c0392b" : r.severity == QLatin1String("medium") ? "#d68910" : "#2471a3";
        h += QStringLiteral("<tr><td><span style='color:%1;font-weight:bold'>%2</span></td><td>%3</td><td>%4</td></tr>")
                 .arg(color, r.severity.toUpper(), htmlEscape(r.column), htmlEscape(r.message));
    }
    h += QStringLiteral("</table>");
    return h;
}

QueryResult groupBy(Database &db, const QString &table, const QString &groupColumn, const QString &valueColumn,
                    const QString &func, int limit)
{
    QString f = func.toUpper();
    static const QStringList allowed = QStringList() << "SUM" << "AVG" << "COUNT" << "MIN" << "MAX";
    if (!allowed.contains(f)) f = QStringLiteral("SUM");
    QString value = (valueColumn.isEmpty() || valueColumn == QLatin1String("*")) ? QStringLiteral("*") : Database::quoteIdent(valueColumn);
    if (value == QLatin1String("*")) f = QStringLiteral("COUNT");
    return db.query(QStringLiteral("SELECT %1 AS label, %2(%3) AS value FROM %4 GROUP BY %1 ORDER BY value DESC LIMIT %5")
                        .arg(Database::quoteIdent(groupColumn), f, value, Database::quoteIdent(table)).arg(limit));
}

} // namespace Analyzer
