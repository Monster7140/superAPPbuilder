#include "gridcolumns.h"
#include "compat.h"
#include "database.h"
#include "numberformat.h"

#include <QDateTime>
#include <QRegExp>

// ---------------------------------------------------------------- column settings

namespace {

QStringList splitBars(const QString &line)
{
    QStringList out;
    QString cur;
    for (int i = 0; i < line.size(); ++i) {
        if (line.at(i) == '\\' && i + 1 < line.size() && line.at(i + 1) == '|') { cur += '|'; ++i; continue; }
        if (line.at(i) == '|') { out << cur.trimmed(); cur.clear(); continue; }
        cur += line.at(i);
    }
    out << cur.trimmed();
    return out;
}

QString escaped(QString s) { return s.replace('\n', ' ').replace('|', QStringLiteral("\\|")); }

bool truthy(const QVariant &v)
{
    const QString s = v.toString().trimmed().toLower();
    return !(s.isEmpty() || s == QLatin1String("false") || s == QLatin1String("0") || s == QLatin1String("no") || s == QLatin1String("off"));
}

QString numberOrText(const QString &v, bool dateColumn)
{
    const QString t = v.trimmed();
    if (dateColumn) {
        QRegExp rel(QStringLiteral("today\\s*(([+-])\\s*(\\d+))?"), Qt::CaseInsensitive);
        if (rel.exactMatch(t)) {
            const int days = rel.cap(3).toInt() * (rel.cap(2) == QLatin1String("-") ? -1 : 1);
            return QStringLiteral("date('now', 'localtime', '%1 days')").arg(days);
        }
        QDateTime dt;
        if (NumberFormat::parseDate(t, &dt)) return '\'' + NumberFormat::plain(dt) + '\'';
    }
    double d = 0;
    if (NumberFormat::parseNumber(t, &d)) return QString::number(d, 'g', 15);
    return '\'' + QString(t).replace('\'', QStringLiteral("''")) + '\'';
}

QString likeText(const QString &s)
{
    QString t = s;
    t.replace('\\', QStringLiteral("\\\\")).replace('%', QStringLiteral("\\%")).replace('_', QStringLiteral("\\_"));
    return t.replace('\'', QStringLiteral("''"));
}

} // namespace

QStringList GridColumn::keys()
{
    return QStringList() << "title" << "type" << "format" << "align" << "width" << "total" << "formula" << "list" << "listFrom"
                         << "min" << "max" << "pattern" << "maxLength" << "message" << "hidden" << "readOnly" << "required" << "unique";
}

bool GridColumn::set(const QString &keyIn, const QVariant &value)
{
    const QString k = keyIn.trimmed().toLower();
    const QString s = value.type() == QVariant::List || value.type() == QVariant::StringList
        ? value.toStringList().join(QStringLiteral(", ")) : value.toString().trimmed();
    if (k == QLatin1String("title")) title = s;
    else if (k == QLatin1String("type")) type = s.toLower();
    else if (k == QLatin1String("format")) format = s;
    else if (k == QLatin1String("align")) align = s.toLower();
    else if (k == QLatin1String("total")) total = s.toLower() == QLatin1String("none") ? QString() : s.toLower() == QLatin1String("average") ? QStringLiteral("avg") : s.toLower();
    else if (k == QLatin1String("formula")) formula = s.startsWith('=') ? s.mid(1).trimmed() : s;
    else if (k == QLatin1String("list")) list = s;
    else if (k == QLatin1String("listfrom")) listFrom = s;
    else if (k == QLatin1String("min") || k == QLatin1String("minimum")) minimum = s;
    else if (k == QLatin1String("max") || k == QLatin1String("maximum")) maximum = s;
    else if (k == QLatin1String("pattern")) pattern = s;
    else if (k == QLatin1String("message")) message = s;
    else if (k == QLatin1String("maxlength")) maxLength = qMax(0, value.toInt());
    else if (k == QLatin1String("width")) width = qBound(0, value.toInt(), 2000);
    else if (k == QLatin1String("hidden")) hidden = truthy(value);
    else if (k == QLatin1String("visible")) hidden = !truthy(value);
    else if (k == QLatin1String("readonly")) readOnly = truthy(value);
    else if (k == QLatin1String("required")) required = truthy(value);
    else if (k == QLatin1String("unique")) unique = truthy(value);
    else return false;
    return true;
}

QVariant GridColumn::get(const QString &keyIn) const
{
    const QString k = keyIn.trimmed().toLower();
    if (k == QLatin1String("name")) return name;
    if (k == QLatin1String("title")) return title;
    if (k == QLatin1String("type")) return type;
    if (k == QLatin1String("format")) return format;
    if (k == QLatin1String("align")) return align;
    if (k == QLatin1String("total")) return total;
    if (k == QLatin1String("formula")) return formula;
    if (k == QLatin1String("list")) return list;
    if (k == QLatin1String("listfrom")) return listFrom;
    if (k == QLatin1String("min")) return minimum;
    if (k == QLatin1String("max")) return maximum;
    if (k == QLatin1String("pattern")) return pattern;
    if (k == QLatin1String("message")) return message;
    if (k == QLatin1String("maxlength")) return maxLength;
    if (k == QLatin1String("width")) return width;
    if (k == QLatin1String("hidden")) return hidden;
    if (k == QLatin1String("readonly")) return readOnly;
    if (k == QLatin1String("required")) return required;
    if (k == QLatin1String("unique")) return unique;
    return QVariant();
}

bool GridColumn::hasSettings() const { return toText() != escaped(name); }

QString GridColumn::toText() const
{
    QStringList p;
    p << escaped(name);
    foreach (const QString &k, keys()) {
        const QVariant v = get(k);
        if (v.type() == QVariant::Bool) { if (v.toBool()) p << k; continue; }
        if (v.type() == QVariant::Int) { if (v.toInt() > 0) p << k + '=' + v.toString(); continue; }
        if (!v.toString().isEmpty()) p << k + '=' + (k == QLatin1String("formula") ? QStringLiteral("=") : QString()) + escaped(v.toString());
    }
    return p.join(QStringLiteral(" | "));
}

GridColumn GridColumn::fromText(const QString &line)
{
    GridColumn c;
    const QStringList p = splitBars(line);
    c.name = p.value(0);
    for (int i = 1; i < p.size(); ++i) {
        const int eq = p.at(i).indexOf('=');
        if (eq < 0) c.set(p.at(i), true);
        else c.set(p.at(i).left(eq), p.at(i).mid(eq + 1));
    }
    return c;
}

QList<GridColumn> GridColumn::parse(const QString &text)
{
    QList<GridColumn> out;
    foreach (const QString &l, text.split('\n')) {
        const QString t = l.trimmed();
        if (t.isEmpty() || t.startsWith(QLatin1String("//"))) continue;
        const GridColumn c = fromText(t);
        if (!c.name.isEmpty()) out << c;
    }
    return out;
}

QString GridColumn::join(const QList<GridColumn> &columns)
{
    QStringList l;
    foreach (const GridColumn &c, columns) l << c.toText();
    return l.join('\n');
}

// ---------------------------------------------------------------- conditions

int GridCondition::operands(const QString &op)
{
    if (op == QLatin1String("between")) return 2;
    static const QStringList none = QStringList() << "" << "blank" << "not blank" << "above average" << "below average"
                                                  << "duplicate" << "unique" << "this month" << "this year";
    return none.contains(op) ? 0 : 1;
}

QList<QPair<QString, QString> > GridCondition::operators(bool numeric)
{
    QList<QPair<QString, QString> > l;
#define OP(id, label) l << qMakePair(QString::fromLatin1(id), QCoreApplication::translate("Grid", label))
    OP("", "(no condition)");
    OP("=", "equals"); OP("<>", "does not equal");
    if (!numeric) { OP("contains", "contains"); OP("not contains", "does not contain"); OP("starts", "begins with"); OP("ends", "ends with"); }
    OP(">", "greater than / after"); OP(">=", "at least"); OP("<", "less than / before"); OP("<=", "at most"); OP("between", "between");
    OP("top", "top N"); OP("bottom", "bottom N");
    if (numeric) { OP("above average", "above average"); OP("below average", "below average"); }
    else { OP("last days", "in the last N days"); OP("this month", "this month"); OP("this year", "this year"); }
    OP("blank", "is blank"); OP("not blank", "is not blank"); OP("duplicate", "duplicate values"); OP("unique", "unique values");
#undef OP
    return l;
}

QString GridCondition::toSql(const QString &column, const QString &source, bool dateColumn) const
{
    const QString c = Database::quoteIdent(column);
    const QString va = numberOrText(a, dateColumn), vb = numberOrText(b, dateColumn);
    const bool text = va.startsWith('\'') && !dateColumn;
    const QString nocase = text ? QStringLiteral(" COLLATE NOCASE") : QString();
    if (op == QLatin1String("=")) return a.trimmed().isEmpty() ? QStringLiteral("(%1 IS NULL OR %1 = '')").arg(c) : QStringLiteral("%1 = %2%3").arg(c, va, nocase);
    if (op == QLatin1String("<>")) return a.trimmed().isEmpty() ? QStringLiteral("(%1 IS NOT NULL AND %1 <> '')").arg(c)
                                                                : QStringLiteral("(%1 IS NULL OR %1 <> %2%3)").arg(c, va, nocase);
    if (op == QLatin1String(">") || op == QLatin1String(">=") || op == QLatin1String("<") || op == QLatin1String("<=")) {
        // numbers only: in SQLite every text is greater than every number
        const QString guard = text || dateColumn ? QStringLiteral("%1 IS NOT NULL AND ").arg(c) : QStringLiteral("typeof(%1) IN ('integer', 'real') AND ").arg(c);
        return '(' + guard + QStringLiteral("%1 %2 %3)").arg(c, op, va);
    }
    if (op == QLatin1String("between")) return QStringLiteral("(%1 BETWEEN %2 AND %3)").arg(c, va, vb);
    const QString esc = QStringLiteral(" ESCAPE '\\'");
    if (op == QLatin1String("contains")) return QStringLiteral("CAST(%1 AS TEXT) LIKE '%%2%'").arg(c, likeText(a)) + esc;
    if (op == QLatin1String("not contains")) return QStringLiteral("(%1 IS NULL OR CAST(%1 AS TEXT) NOT LIKE '%%2%'").arg(c, likeText(a)) + esc + ')';
    if (op == QLatin1String("starts")) return QStringLiteral("CAST(%1 AS TEXT) LIKE '%2%'").arg(c, likeText(a)) + esc;
    if (op == QLatin1String("ends")) return QStringLiteral("CAST(%1 AS TEXT) LIKE '%%2'").arg(c, likeText(a)) + esc;
    if (op == QLatin1String("blank")) return QStringLiteral("(%1 IS NULL OR %1 = '')").arg(c);
    if (op == QLatin1String("not blank")) return QStringLiteral("(%1 IS NOT NULL AND %1 <> '')").arg(c);
    if (op == QLatin1String("top") || op == QLatin1String("bottom"))
        return QStringLiteral("%1 IN (SELECT %1 FROM %2 WHERE %1 IS NOT NULL AND %1 <> '' ORDER BY %1 %3 LIMIT %4)")
            .arg(c, source, op == QLatin1String("top") ? QStringLiteral("DESC") : QStringLiteral("ASC")).arg(qMax(1, a.trimmed().toInt()));
    if (op == QLatin1String("above average")) return QStringLiteral("(%1 IS NOT NULL AND %1 > (SELECT AVG(%1) FROM %2))").arg(c, source);
    if (op == QLatin1String("below average")) return QStringLiteral("(%1 IS NOT NULL AND %1 < (SELECT AVG(%1) FROM %2))").arg(c, source);
    if (op == QLatin1String("duplicate") || op == QLatin1String("unique"))
        return QStringLiteral("%1 IN (SELECT %1 FROM %2 WHERE %1 IS NOT NULL AND %1 <> '' GROUP BY %1 HAVING COUNT(*) %3)")
            .arg(c, source, op == QLatin1String("unique") ? QStringLiteral("= 1") : QStringLiteral("> 1"));
    if (op == QLatin1String("last days"))
        return QStringLiteral("(date(%1) > date('now', 'localtime', '-%2 days') AND date(%1) <= date('now', 'localtime'))").arg(c).arg(qMax(1, a.trimmed().toInt()));
    if (op == QLatin1String("this month")) return QStringLiteral("strftime('%Y-%m', %1) = strftime('%Y-%m', 'now', 'localtime')").replace(QLatin1String("%1"), c);
    if (op == QLatin1String("this year")) return QStringLiteral("strftime('%Y', %1) = strftime('%Y', 'now', 'localtime')").replace(QLatin1String("%1"), c);
    return QStringLiteral("1");
}

bool GridCondition::parse(const QString &textIn, GridCondition *out)
{
    const QString t = textIn.trimmed();
    GridCondition c;
    struct { const char *re; const char *op; } forms[] = {
        {"between\\s+(.+)\\s+and\\s+(.+)", "between"}, {"(?:does\\s+)?not\\s+contains?\\s+(.+)", "not contains"}, {"contains\\s+(.+)", "contains"},
        {"(?:starts|begins)\\s+(.+)", "starts"}, {"ends\\s+(.+)", "ends"},
        {"(?:is\\s+)?not\\s+(?:blank|empty)", "not blank"}, {"(?:is\\s+)?(?:blank|empty)", "blank"},
        {"top\\s+(\\d+)", "top"}, {"bottom\\s+(\\d+)", "bottom"}, {"above\\s+average", "above average"}, {"below\\s+average", "below average"},
        {"(?:is\\s+)?duplicates?", "duplicate"}, {"(?:is\\s+)?unique", "unique"}, {"(?:in\\s+)?(?:the\\s+)?last\\s+(\\d+)\\s+days", "last days"},
        {"(?:in\\s+)?this\\s+month", "this month"}, {"(?:in\\s+)?this\\s+year", "this year"}, {"overdue", "overdue"},
        {"(>=|<=|<>|!=|==|=|>|<)\\s*(.*)", ""}, {"is\\s+(.+)", "="}, {0, 0}};
    for (int i = 0; forms[i].re; ++i) {
        QRegExp re(QLatin1String(forms[i].re), Qt::CaseInsensitive);
        if (!re.exactMatch(t)) continue;
        c.op = QLatin1String(forms[i].op);
        c.a = re.captureCount() >= 1 ? re.cap(1).trimmed() : QString();
        c.b = re.captureCount() >= 2 ? re.cap(2).trimmed() : QString();
        // "starts with C": taken off here, because QRegExp keeps the optional word in the capture
        if ((c.op == QLatin1String("starts") || c.op == QLatin1String("ends")) && c.a.startsWith(QLatin1String("with "), Qt::CaseInsensitive)) c.a = c.a.mid(5).trimmed();
        if (c.op == QLatin1String("overdue")) { c.op = QStringLiteral("<"); c.a = QStringLiteral("today"); }
        else if (c.op.isEmpty()) {
            c.op = c.a == QLatin1String("!=") ? QStringLiteral("<>") : c.a == QLatin1String("==") ? QStringLiteral("=") : c.a;
            c.a = c.b;
            c.b.clear();
        }
        // quoted text: Status = "Late"
        QString *vals[] = {&c.a, &c.b};
        for (int k = 0; k < 2; ++k) {
            QString &v = *vals[k];
            if (v.size() >= 2 && (v.startsWith('"') || v.startsWith('\'')) && v.endsWith(v.at(0))) v = v.mid(1, v.size() - 2);
        }
        if (out) *out = c;
        return true;
    }
    return false;
}

QString GridFilter::toSql(const QString &column, const QString &source, bool dateColumn) const
{
    QStringList parts;
    if (!condition.op.isEmpty()) parts << condition.toSql(column, source, dateColumn);
    if (useValues) {
        const QString c = Database::quoteIdent(column);
        QStringList ors, vals;
        foreach (const QString &v, values) vals << '\'' + QString(v).replace('\'', QStringLiteral("''")) + '\'';
        if (!vals.isEmpty()) ors << QStringLiteral("CAST(%1 AS TEXT) IN (%2)").arg(c, vals.join(QStringLiteral(", ")));
        if (blanks) ors << QStringLiteral("%1 IS NULL OR %1 = ''").arg(c);
        parts << (ors.isEmpty() ? QStringLiteral("0") : '(' + ors.join(QStringLiteral(" OR ")) + ')');
    }
    return parts.join(QStringLiteral(" AND "));
}

// ---------------------------------------------------------------- conditional formatting

bool GridRule::namedStyle(const QString &name, CellStyle *s)
{
    static const char *looks[][3] = {
        {"red", "#FCE4E2", "#B3261E"}, {"green", "#DFF3E6", "#17683A"}, {"yellow", "#FFF3C4", "#7A5600"}, {"blue", "#E1E9FF", "#2743A8"},
        {"orange", "#FFE8D1", "#9A4A00"}, {"purple", "#EFE3FD", "#6B2FB3"}, {"gray", "#ECEEF2", "#4B5262"}, {"grey", "#ECEEF2", "#4B5262"}, {0, 0, 0}};
    for (int i = 0; looks[i][0]; ++i)
        if (name.compare(QLatin1String(looks[i][0]), Qt::CaseInsensitive) == 0) {
            s->background = QLatin1String(looks[i][1]);
            s->color = QLatin1String(looks[i][2]);
            return true;
        }
    return false;
}

GridRule GridRule::parse(const QString &line, const QStringList &columns)
{
    GridRule r;
    r.text = line.trimmed();
    const int colon = r.text.lastIndexOf(':');
    if (colon <= 0) { r.error = QStringLiteral("Write a rule as  condition : look  (for example  Amount > 100 : green)"); return r; }
    const QString cond = r.text.left(colon).trimmed();

    // the look
    QColor first;
    foreach (const QString &w, r.text.mid(colon + 1).split(QRegExp(QStringLiteral("[\\s,]+")), SGAB_SKIP_EMPTY)) {
        const QString l = w.toLower();
        const QString val = w.section('=', 1);
        if (l == QLatin1String("row")) r.wholeRow = true;
        else if (l == QLatin1String("bold")) r.style.bold = true;
        else if (l == QLatin1String("italic")) r.style.italic = true;
        else if (l == QLatin1String("underline")) r.style.underline = true;
        else if (l == QLatin1String("bar") || l == QLatin1String("databar")) r.kind = Bar;
        else if (l == QLatin1String("scale") || l == QLatin1String("colorscale")) r.kind = Scale;
        else if (l == QLatin1String("icons") || l == QLatin1String("arrows")) r.kind = Icons;
        else if (l.startsWith(QLatin1String("text=")) && QColor(val).isValid()) r.style.color = QColor(val).name();
        else if (l.startsWith(QLatin1String("background=")) && QColor(val).isValid()) r.style.background = QColor(val).name();
        else if (r.kind == Bar || r.kind == Scale) {
            // plain, stronger colours for bars and scales
            static const char *strong[][2] = {{"red", "#F8696B"}, {"green", "#63BE7B"}, {"yellow", "#FFEB84"}, {"blue", "#5C8DF6"},
                                              {"orange", "#F5A55A"}, {"purple", "#A77BF3"}, {"white", "#FFFFFF"}, {"gray", "#B8BFCC"}, {0, 0}};
            QColor c;
            for (int i = 0; strong[i][0]; ++i) if (l == QLatin1String(strong[i][0])) c = QColor(QLatin1String(strong[i][1]));
            if (!c.isValid()) c = QColor(w);
            if (c.isValid()) r.colors << c; else r.error = QStringLiteral("Unknown colour '%1'").arg(w);
        }
        else if (namedStyle(l, &r.style)) {}
        else if (QColor(w).isValid()) r.style.background = QColor(w).name();
        else r.error = QStringLiteral("Unknown look '%1' (use red, green, yellow, blue, #RRGGBB, text=#RRGGBB, bold, italic, row, bar, scale or icons)").arg(w);
    }
    if (r.kind == Bar && r.colors.isEmpty()) r.colors << QColor(0x5C, 0x8D, 0xF6);
    if (r.kind == Scale && r.colors.size() < 2) { r.colors.clear(); r.colors << QColor(0xF8, 0x69, 0x6B) << QColor(0xFF, 0xEB, 0x84) << QColor(0x63, 0xBE, 0x7B); }
    if (!r.error.isEmpty()) return r;

    // the condition
    if (cond.startsWith('=')) { r.formula = cond; return r; }
    QString rest;
    if (cond.startsWith('[')) {
        const QString n = cond.mid(1, cond.indexOf(']') - 1);
        foreach (const QString &c, columns) if (c.compare(n, Qt::CaseInsensitive) == 0) r.column = c;
        rest = cond.mid(cond.indexOf(']') + 1).trimmed();
    } else {
        foreach (const QString &c, columns)
            if (c.size() > r.column.size() && cond.startsWith(c, Qt::CaseInsensitive) && (cond.size() == c.size() || !(cond.at(c.size()).isLetterOrNumber() || cond.at(c.size()) == '_')))
                r.column = c;
        rest = cond.mid(r.column.size()).trimmed();
    }
    if (r.column.isEmpty()) { r.error = QStringLiteral("No column in '%1'").arg(cond); return r; }
    if (rest.isEmpty()) return r;
    if (!GridCondition::parse(rest, &r.condition)) r.error = QStringLiteral("Cannot read the condition '%1'").arg(rest);
    return r;
}

QList<GridRule> GridRule::parseAll(const QString &text, const QStringList &columns)
{
    QList<GridRule> out;
    foreach (const QString &l, text.split('\n'))
        if (!l.trimmed().isEmpty() && !l.trimmed().startsWith(QLatin1String("//"))) out << parse(l, columns);
    return out;
}
