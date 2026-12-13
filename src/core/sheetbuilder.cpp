#include "sheetbuilder.h"
#include "compat.h"
#include "importer.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QRegExp>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

// ---------------------------------------------------------------- definition <-> JSON

QJsonObject SheetDefinition::toJson() const
{
    QJsonObject o;
    o["name"] = name;
    o["from"] = from;
    QJsonArray ja;
    foreach (const SheetJoin &j, joins) {
        QJsonObject x;
        x["table"] = j.table;
        x["type"] = j.type;
        x["on"] = j.on;
        ja << x;
    }
    o["joins"] = ja;
    QJsonArray ca;
    foreach (const SheetColumn &c, columns) {
        QJsonObject x;
        x["title"] = c.title;
        x["expr"] = c.expr;
        ca << x;
    }
    o["columns"] = ca;
    o["filter"] = filter;
    o["sort"] = sort;
    o["limit"] = limit;
    o["distinct"] = distinct;
    return o;
}

SheetDefinition SheetDefinition::fromJson(const QJsonObject &o)
{
    SheetDefinition d;
    d.name = o.value("name").toString();
    d.from = o.value("from").toString();
    foreach (const QJsonValue &v, o.value("joins").toArray()) {
        QJsonObject x = v.toObject();
        SheetJoin j;
        j.table = x.value("table").toString();
        j.type = x.value("type").toString(QStringLiteral("left"));
        j.on = x.value("on").toString();
        d.joins << j;
    }
    foreach (const QJsonValue &v, o.value("columns").toArray()) {
        SheetColumn c;
        if (v.isString()) c.expr = v.toString();
        else {
            QJsonObject x = v.toObject();
            c.title = x.value("title").toString();
            c.expr = x.value("expr").toString();
            if (c.expr.isEmpty()) c.expr = x.value("formula").toString();
        }
        d.columns << c;
    }
    d.filter = o.value("filter").toString();
    d.sort = o.value("sort").toString();
    d.limit = o.value("limit").toInt();
    d.distinct = o.value("distinct").toBool();
    return d;
}

SheetDefinition SheetDefinition::fromVariant(const QVariant &v)
{
    return fromJson(QJsonObject::fromVariantMap(v.toMap()));
}

namespace SheetBuilder {

// ---------------------------------------------------------------- formula translation

namespace {

enum TokType { TRef, TStr, TNum, TIdent, TOp, TOpen, TClose, TComma };
struct Tok { TokType t; QString s; };

bool tokenize(const QString &src, QList<Tok> &out, QString *error)
{
    int i = 0, n = src.size();
    while (i < n) {
        QChar c = src.at(i);
        if (c.isSpace()) { ++i; continue; }
        if (c == '[') {
            int j = src.indexOf(']', i + 1);
            if (j < 0) { if (error) *error = QStringLiteral("Missing ] in formula"); return false; }
            out << Tok{TRef, src.mid(i + 1, j - i - 1).trimmed()};
            i = j + 1;
            continue;
        }
        if (c == '"' || c == '\'') {
            QString s;
            int j = i + 1;
            for (;;) {
                if (j >= n) { if (error) *error = QStringLiteral("Unterminated text in formula"); return false; }
                if (src.at(j) == c) {
                    if (j + 1 < n && src.at(j + 1) == c) { s += c; j += 2; continue; }
                    break;
                }
                s += src.at(j++);
            }
            out << Tok{TStr, s};
            i = j + 1;
            continue;
        }
        if (c.isDigit() || (c == '.' && i + 1 < n && src.at(i + 1).isDigit())) {
            int j = i;
            while (j < n && (src.at(j).isDigit() || src.at(j) == '.')) ++j;
            if (j < n && (src.at(j) == 'e' || src.at(j) == 'E')) {
                ++j;
                if (j < n && (src.at(j) == '+' || src.at(j) == '-')) ++j;
                while (j < n && src.at(j).isDigit()) ++j;
            }
            out << Tok{TNum, src.mid(i, j - i)};
            i = j;
            continue;
        }
        if (c.isLetter() || c == '_') {
            int j = i;
            while (j < n && (src.at(j).isLetterOrNumber() || src.at(j) == '_' || src.at(j) == '.')) ++j;
            out << Tok{TIdent, src.mid(i, j - i)};
            i = j;
            continue;
        }
        if (c == '(') { out << Tok{TOpen, "("}; ++i; continue; }
        if (c == ')') { out << Tok{TClose, ")"}; ++i; continue; }
        if (c == ',' || c == ';') { out << Tok{TComma, ","}; ++i; continue; }
        QString two = src.mid(i, 2);
        if (two == "<=" || two == ">=" || two == "<>" || two == "!=" || two == "==") {
            out << Tok{TOp, two == "!=" ? QStringLiteral("<>") : two == "==" ? QStringLiteral("=") : two};
            i += 2;
            continue;
        }
        if (QStringLiteral("=<>+-*/&%").contains(c)) { out << Tok{TOp, QString(c)}; ++i; continue; }
        if (error) *error = QStringLiteral("Unexpected character '%1' in formula").arg(c);
        return false;
    }
    return true;
}

struct Translator {
    const QList<Tok> &toks;
    const std::function<QString(const QString &)> &resolve;
    bool aggregate = false;
    QString error;

    Translator(const QList<Tok> &t, const std::function<QString(const QString &)> &r) : toks(t), resolve(r) {}

    QString ref(const QString &name)
    {
        if (resolve) {
            QString r = resolve(name);
            if (r.isEmpty() && error.isEmpty()) error = QStringLiteral("Unknown column [%1]").arg(name);
            return r;
        }
        QStringList parts = name.split('.');
        if (parts.size() == 2) return Database::quoteIdent(parts.at(0)) + '.' + Database::quoteIdent(parts.at(1));
        return Database::quoteIdent(name);
    }

    static QString lit(const QString &s)
    {
        return '\'' + QString(s).replace('\'', QStringLiteral("''")) + '\'';
    }

    // translates toks[from, to)
    QString range(int from, int to)
    {
        QString out;
        for (int i = from; i < to && error.isEmpty(); ++i) {
            const Tok &t = toks.at(i);
            QString piece;
            switch (t.t) {
            case TRef: piece = ref(t.s); break;
            case TStr: piece = lit(t.s); break;
            case TNum: piece = t.s; break;
            case TOp: piece = t.s == "&" ? QStringLiteral("||") : t.s; break;
            case TOpen: {
                int close = matching(i);
                if (close < 0) return QString();
                piece = '(' + range(i + 1, close) + ')';
                i = close;
                break;
            }
            case TClose: error = QStringLiteral("Unbalanced )"); return QString();
            case TComma: error = QStringLiteral("Unexpected , (separate function arguments only)"); return QString();
            case TIdent: {
                if (i + 1 < to && toks.at(i + 1).t == TOpen) {
                    int close = matching(i + 1);
                    if (close < 0) return QString();
                    QList<QPair<int, int> > args;
                    int start = i + 2, depth = 0;
                    for (int k = i + 2; k < close; ++k) {
                        if (toks.at(k).t == TOpen) ++depth;
                        else if (toks.at(k).t == TClose) --depth;
                        else if (toks.at(k).t == TComma && depth == 0) { args << qMakePair(start, k); start = k + 1; }
                    }
                    if (start < close || !args.isEmpty()) args << qMakePair(start, close);
                    QStringList a;
                    for (int k = 0; k < args.size(); ++k) a << range(args.at(k).first, args.at(k).second);
                    piece = function(t.s.toUpper(), a);
                    i = close;
                } else {
                    QString u = t.s.toUpper();
                    static const QStringList kw = QStringList() << "AND" << "OR" << "NOT" << "IS" << "NULL" << "LIKE" << "IN" << "BETWEEN" << "ASC" << "DESC";
                    if (kw.contains(u)) piece = u;
                    else if (u == "TRUE") piece = "1";
                    else if (u == "FALSE") piece = "0";
                    else piece = ref(t.s);
                }
                break;
            }
            }
            if (!out.isEmpty() && !piece.isEmpty()) out += ' ';
            out += piece;
        }
        return out;
    }

    int matching(int open)
    {
        int depth = 0;
        for (int k = open; k < toks.size(); ++k) {
            if (toks.at(k).t == TOpen) ++depth;
            else if (toks.at(k).t == TClose && --depth == 0) return k;
        }
        error = QStringLiteral("Missing )");
        return -1;
    }

    QString need(const QString &fn, const QStringList &a, int min, int max)
    {
        if (a.size() < min || (max >= 0 && a.size() > max))
            error = QStringLiteral("%1 expects %2 argument(s)").arg(fn).arg(min == max ? QString::number(min) : QStringLiteral("%1-%2").arg(min).arg(max < 0 ? QStringLiteral("n") : QString::number(max)));
        return QString();
    }

    QString function(const QString &f, const QStringList &a)
    {
        if (!error.isEmpty()) return QString();
        if (f == "IF") { need(f, a, 2, 3); return QStringLiteral("(CASE WHEN %1 THEN %2 ELSE %3 END)").arg(a.value(0), a.value(1), a.value(2, "NULL")); }
        if (f == "IFERROR" || f == "IFNULL" || f == "COALESCE" || f == "NZ") { need(f, a, 2, -1); return QStringLiteral("COALESCE(%1)").arg(a.join(", ")); }
        if (f == "AND" || f == "OR") { need(f, a, 1, -1); return '(' + a.join(' ' + f + ' ') + ')'; }
        if (f == "NOT") { need(f, a, 1, 1); return QStringLiteral("(NOT %1)").arg(a.value(0)); }
        if (f == "ROUND") { need(f, a, 1, 2); return QStringLiteral("ROUND(%1, %2)").arg(a.value(0), a.value(1, "0")); }
        if (f == "ABS") { need(f, a, 1, 1); return QStringLiteral("ABS(%1)").arg(a.value(0)); }
        if (f == "INT") { need(f, a, 1, 1); return QStringLiteral("CAST(%1 AS INTEGER)").arg(a.value(0)); }
        if (f == "LEFT") { need(f, a, 1, 2); return QStringLiteral("SUBSTR(%1, 1, %2)").arg(a.value(0), a.value(1, "1")); }
        if (f == "RIGHT") { need(f, a, 1, 2); return QStringLiteral("SUBSTR(%1, -(%2))").arg(a.value(0), a.value(1, "1")); }
        if (f == "MID") { need(f, a, 3, 3); return QStringLiteral("SUBSTR(%1, %2, %3)").arg(a.value(0), a.value(1), a.value(2)); }
        if (f == "LEN") { need(f, a, 1, 1); return QStringLiteral("LENGTH(%1)").arg(a.value(0)); }
        if (f == "UPPER" || f == "LOWER" || f == "TRIM") { need(f, a, 1, 1); return QStringLiteral("%1(%2)").arg(f, a.value(0)); }
        if (f == "CONCAT" || f == "CONCATENATE") {
            need(f, a, 1, -1);
            QStringList p;
            foreach (const QString &x, a) p << QStringLiteral("COALESCE(%1, '')").arg(x);
            return '(' + p.join(QStringLiteral(" || ")) + ')';
        }
        if (f == "SUBSTITUTE" || f == "REPLACE") { need(f, a, 3, 3); return QStringLiteral("REPLACE(%1, %2, %3)").arg(a.value(0), a.value(1), a.value(2)); }
        if (f == "VALUE") { need(f, a, 1, 1); return QStringLiteral("CAST(%1 AS REAL)").arg(a.value(0)); }
        if (f == "TEXT") { need(f, a, 1, 2); return QStringLiteral("CAST(%1 AS TEXT)").arg(a.value(0)); }
        if (f == "YEAR" || f == "MONTH" || f == "DAY") {
            need(f, a, 1, 1);
            QString fmt = f == "YEAR" ? "%Y" : f == "MONTH" ? "%m" : "%d";
            return QStringLiteral("CAST(strftime('%1', %2) AS INTEGER)").arg(fmt, a.value(0));
        }
        if (f == "TODAY") return QStringLiteral("date('now', 'localtime')");
        if (f == "NOW") return QStringLiteral("datetime('now', 'localtime')");
        if (f == "ISBLANK") { need(f, a, 1, 1); return QStringLiteral("(%1 IS NULL OR %1 = '')").arg(a.value(0)); }
        if (f == "SUM" || f == "AVERAGE" || f == "AVG" || f == "COUNT" || f == "COUNTA" || f == "MIN" || f == "MAX" || f == "COUNTDISTINCT") {
            if ((f == "MIN" || f == "MAX") && a.size() > 1) return QStringLiteral("%1(%2)").arg(f, a.join(", "));   // scalar min/max
            aggregate = true;
            if (f == "COUNT" && a.isEmpty()) return QStringLiteral("COUNT(*)");
            need(f, a, 1, 1);
            if (f == "COUNTDISTINCT") return QStringLiteral("COUNT(DISTINCT %1)").arg(a.value(0));
            QString sf = f == "AVERAGE" ? QStringLiteral("AVG") : f == "COUNTA" ? QStringLiteral("COUNT") : f;
            return QStringLiteral("%1(%2)").arg(sf, a.value(0));
        }
        error = QStringLiteral("Unknown function %1()").arg(f);
        return QString();
    }
};

} // namespace

QString formulaToSql(const QString &formula, bool *aggregate, QString *error, const std::function<QString(const QString &)> &resolve)
{
    QString f = formula.trimmed();
    if (aggregate) *aggregate = false;
    if (f.startsWith(QLatin1String("sql:"), Qt::CaseInsensitive)) {
        QString s = f.mid(4).trimmed();
        if (aggregate) *aggregate = QRegExp(QStringLiteral("\\b(SUM|AVG|COUNT|MIN|MAX|GROUP_CONCAT|TOTAL)\\s*\\("), Qt::CaseInsensitive).indexIn(s) >= 0;
        return s;
    }
    if (f.startsWith('=')) f = f.mid(1);
    if (f.isEmpty()) { if (error) *error = QStringLiteral("Empty formula"); return QString(); }
    QList<Tok> toks;
    QString err;
    if (!tokenize(f, toks, &err)) { if (error) *error = err; return QString(); }
    Translator t(toks, resolve);
    QString sql = t.range(0, toks.size());
    if (!t.error.isEmpty()) { if (error) *error = t.error; return QString(); }
    if (aggregate) *aggregate = t.aggregate;
    return sql;
}

// ---------------------------------------------------------------- SQL generation

namespace {

struct Ctx {
    QStringList tables;                         // from + joins, in order
    QMap<QString, QStringList> columns;         // lower(table) -> column names
    QString realTable(const QString &t) const
    {
        foreach (const QString &x, tables) if (x.compare(t, Qt::CaseInsensitive) == 0) return x;
        return QString();
    }
    QString resolve(const QString &ref, const QStringList &only = QStringList()) const
    {
        QString r = ref.trimmed();
        int dot = r.lastIndexOf('.');
        if (dot > 0) {
            QString t = realTable(r.left(dot));
            if (!t.isEmpty()) {
                foreach (const QString &c, columns.value(t.toLower()))
                    if (c.compare(r.mid(dot + 1).trimmed(), Qt::CaseInsensitive) == 0) return Database::quoteIdent(t) + '.' + Database::quoteIdent(c);
                return QString();
            }
        }
        foreach (const QString &t, only.isEmpty() ? tables : only)
            foreach (const QString &c, columns.value(t.toLower()))
                if (c.compare(r, Qt::CaseInsensitive) == 0) return Database::quoteIdent(t) + '.' + Database::quoteIdent(c);
        return QString();
    }
};

QString plainRefName(const QString &expr)
{
    QString e = expr.trimmed();
    if (e.startsWith('=')) e = e.mid(1).trimmed();
    QRegExp re(QStringLiteral("^\\[([^\\]]+)\\]$"));
    if (re.exactMatch(e)) return re.cap(1).section('.', -1).trimmed();
    QRegExp id(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));
    if (id.exactMatch(e)) return e;
    return QString();
}

} // namespace

static bool buildSql(Database &db, const SheetDefinition &def, QString *sqlOut, QStringList *titlesOut, QString *error)
{
    auto fail = [error](const QString &e) { if (error) *error = e; return false; };
    Ctx ctx;
    QStringList all = db.tables();
    auto addTable = [&](const QString &name) -> bool {
        QString real;
        foreach (const QString &t, all) if (t.compare(name.trimmed(), Qt::CaseInsensitive) == 0) real = t;
        if (real.isEmpty()) return false;
        ctx.tables << real;
        ctx.columns.insert(real.toLower(), db.columnNames(real));
        return true;
    };
    if (def.from.trimmed().isEmpty()) return fail(QStringLiteral("Choose the main table (from)"));
    if (!addTable(def.from)) return fail(QStringLiteral("Table '%1' does not exist").arg(def.from));
    auto resolver = [&ctx](const QString &r) { return ctx.resolve(r); };

    QString fromSql = Database::quoteIdent(ctx.tables.first());
    foreach (const SheetJoin &j, def.joins) {
        if (j.table.trimmed().isEmpty()) continue;
        QStringList before = ctx.tables;
        if (!addTable(j.table)) return fail(QStringLiteral("Join: table '%1' does not exist").arg(j.table));
        QString joined = ctx.tables.last();
        QString on;
        QRegExp simple(QStringLiteral("^\\s*\\[?([^\\]=<>]+)\\]?\\s*=\\s*\\[?([^\\]=<>]+)\\]?\\s*$"));
        if (simple.exactMatch(j.on)) {
            QString l = ctx.resolve(simple.cap(1), simple.cap(1).contains('.') ? QStringList() : before);
            QString r = ctx.resolve(simple.cap(2), simple.cap(2).contains('.') ? QStringList() : QStringList() << joined);
            if (l.isEmpty()) return fail(QStringLiteral("Join %1: unknown column [%2]").arg(joined, simple.cap(1).trimmed()));
            if (r.isEmpty()) return fail(QStringLiteral("Join %1: unknown column [%2]").arg(joined, simple.cap(2).trimmed()));
            on = l + QStringLiteral(" = ") + r;
        } else {
            QString err;
            on = formulaToSql(j.on, 0, &err, resolver);
            if (on.isEmpty()) return fail(QStringLiteral("Join %1: %2").arg(joined, err.isEmpty() ? QStringLiteral("missing condition") : err));
        }
        // the same table twice is not supported (no aliases); keep the definition simple
        if (before.contains(joined, Qt::CaseInsensitive)) return fail(QStringLiteral("Table '%1' is used twice").arg(joined));
        fromSql += QStringLiteral(" %1 JOIN %2 ON %3").arg(j.type.compare(QLatin1String("inner"), Qt::CaseInsensitive) == 0 ? QStringLiteral("INNER") : QStringLiteral("LEFT"),
                                                          Database::quoteIdent(joined), on);
    }

    QList<SheetColumn> cols = def.columns;
    if (cols.isEmpty())
        foreach (const QString &c, ctx.columns.value(ctx.tables.first().toLower()))
            if (!c.startsWith('_')) { SheetColumn sc; sc.expr = QStringLiteral("[%1.%2]").arg(ctx.tables.first(), c); sc.title = c; cols << sc; }

    QStringList select, groupBy, titles;
    bool anyAgg = false;
    for (int i = 0; i < cols.size(); ++i) {
        const SheetColumn &c = cols.at(i);
        if (c.expr.trimmed().isEmpty()) continue;
        bool agg = false;
        QString err;
        QString e = formulaToSql(c.expr, &agg, &err, resolver);
        if (e.isEmpty()) return fail(QStringLiteral("Column %1 (%2): %3").arg(i + 1).arg(c.title.isEmpty() ? c.expr : c.title, err));
        QString title = c.title.trimmed();
        if (title.isEmpty()) title = plainRefName(c.expr);
        if (title.isEmpty()) title = QStringLiteral("Column%1").arg(i + 1);
        QString base = title;
        int k = 2;
        while (titles.contains(title, Qt::CaseInsensitive)) title = base + '_' + QString::number(k++);
        titles << title;
        select << e + QStringLiteral(" AS ") + Database::quoteIdent(title);
        if (agg) anyAgg = true;
        else groupBy << e;
    }
    if (select.isEmpty()) return fail(QStringLiteral("Add at least one column"));

    QString where, having;
    if (!def.filter.trimmed().isEmpty()) {
        bool agg = false;
        QString err;
        QString f = formulaToSql(def.filter, &agg, &err, [&ctx, &titles](const QString &r) {
            QString x = ctx.resolve(r);
            if (x.isEmpty()) foreach (const QString &t, titles) if (t.compare(r, Qt::CaseInsensitive) == 0) x = Database::quoteIdent(t);
            return x;
        });
        if (f.isEmpty()) return fail(QStringLiteral("Filter: ") + err);
        (agg ? having : where) = f;
    }
    QStringList order;
    foreach (const QString &part, def.sort.split(',', SGAB_SKIP_EMPTY)) {
        QString p = part.trimmed();
        if (p.isEmpty()) continue;
        QString dir;
        QRegExp re(QStringLiteral("^(.*)\\s+(asc|desc)$"), Qt::CaseInsensitive);
        if (re.exactMatch(p)) { p = re.cap(1).trimmed(); dir = ' ' + re.cap(2).toUpper(); }
        QString name = p;
        if (name.startsWith('[') && name.endsWith(']')) name = name.mid(1, name.size() - 2);
        QString target;
        foreach (const QString &t, titles) if (t.compare(name, Qt::CaseInsensitive) == 0) target = Database::quoteIdent(t);
        if (target.isEmpty()) {
            QString err;
            target = formulaToSql(p, 0, &err, resolver);
            if (target.isEmpty()) return fail(QStringLiteral("Sort: ") + err);
        }
        order << target + dir;
    }
    QString sql = QStringLiteral("SELECT %1%2 FROM %3").arg(def.distinct ? QStringLiteral("DISTINCT ") : QString(), select.join(QStringLiteral(", ")), fromSql);
    if (!where.isEmpty()) sql += QStringLiteral(" WHERE ") + where;
    if (anyAgg && !groupBy.isEmpty()) sql += QStringLiteral(" GROUP BY ") + groupBy.join(QStringLiteral(", "));
    if (!having.isEmpty()) sql += QStringLiteral(" HAVING ") + having;
    if (!order.isEmpty()) sql += QStringLiteral(" ORDER BY ") + order.join(QStringLiteral(", "));
    if (def.limit > 0) sql += QStringLiteral(" LIMIT %1").arg(def.limit);
    if (sqlOut) *sqlOut = sql;
    if (titlesOut) *titlesOut = titles;
    return true;
}

QString toSql(Database &db, const SheetDefinition &def, QString *error)
{
    QString sql;
    if (!buildSql(db, def, &sql, 0, error)) return QString();
    return sql;
}

QueryResult preview(Database &db, const SheetDefinition &def, int maxRows, QString *error)
{
    QueryResult r;
    QString sql;
    if (!buildSql(db, def, &sql, 0, &r.error)) { if (error) *error = r.error; return r; }
    if (maxRows > 0) sql = QStringLiteral("SELECT * FROM (%1) LIMIT %2").arg(sql).arg(maxRows);
    r = db.query(sql);
    if (!r.ok() && error) *error = r.error;
    return r;
}

static void ensureStore(Database &db)
{
    db.query(QStringLiteral("CREATE TABLE IF NOT EXISTS _sgab_sheets (name TEXT PRIMARY KEY COLLATE NOCASE, definition TEXT, built_at TEXT, rows INTEGER)"));
}

QList<SheetDefinition> definitions(Database &db)
{
    QList<SheetDefinition> out;
    ensureStore(db);
    QueryResult r = db.query(QStringLiteral("SELECT definition FROM _sgab_sheets ORDER BY name"));
    foreach (const QVariantList &row, r.rows)
        out << SheetDefinition::fromJson(QJsonDocument::fromJson(row.value(0).toString().toUtf8()).object());
    return out;
}

SheetDefinition definition(Database &db, const QString &name, bool *found)
{
    foreach (const SheetDefinition &d, definitions(db))
        if (d.name.compare(name, Qt::CaseInsensitive) == 0) { if (found) *found = true; return d; }
    if (found) *found = false;
    return SheetDefinition();
}

int build(Database &db, const SheetDefinition &defIn, QString *error)
{
    auto fail = [error](const QString &e) { if (error) *error = e; return -1; };
    SheetDefinition def = defIn;
    def.name = Importer::sanitizeName(def.name.trimmed(), QStringLiteral("CustomSheet"));
    if (def.name.startsWith('_')) return fail(QStringLiteral("Sheet names cannot start with _"));
    QString sql;
    QStringList titles;
    QString err;
    if (!buildSql(db, def, &sql, &titles, &err)) return fail(err);
    // a custom sheet may not read from itself
    if (def.from.compare(def.name, Qt::CaseInsensitive) == 0) return fail(QStringLiteral("A sheet cannot use itself as source"));
    foreach (const SheetJoin &j, def.joins) if (j.table.compare(def.name, Qt::CaseInsensitive) == 0) return fail(QStringLiteral("A sheet cannot use itself as source"));
    ensureStore(db);
    bool isCustom = false;
    definition(db, def.name, &isCustom);
    if (db.hasTable(def.name) && !isCustom)
        return fail(QStringLiteral("A table named '%1' already exists (imported data is never overwritten). Choose another name.").arg(def.name));

    QueryResult r = db.query(sql);
    if (!r.ok()) return fail(r.error);
    // column types from the data
    QStringList types;
    for (int c = 0; c < r.columns.size(); ++c) {
        QVector<QVariant> vals;
        foreach (const QVariantList &row, r.rows) vals << row.value(c);
        types << Importer::inferType(vals);
    }
    QSqlDatabase con = db.connection();
    con.transaction();
    QSqlQuery q(con);
    q.exec(QStringLiteral("DROP TABLE IF EXISTS %1").arg(Database::quoteIdent(def.name)));
    QStringList colDefs;
    colDefs << QStringLiteral("\"_id\" INTEGER PRIMARY KEY");
    for (int c = 0; c < titles.size(); ++c) colDefs << Database::quoteIdent(titles.at(c)) + ' ' + types.value(c, QStringLiteral("TEXT"));
    if (!q.exec(QStringLiteral("CREATE TABLE %1 (%2)").arg(Database::quoteIdent(def.name), colDefs.join(QStringLiteral(", "))))) {
        QString e = q.lastError().text();
        con.rollback();
        return fail(e);
    }
    QStringList qcols, marks;
    foreach (const QString &t, titles) { qcols << Database::quoteIdent(t); marks << QStringLiteral("?"); }
    q.prepare(QStringLiteral("INSERT INTO %1 (%2) VALUES (%3)").arg(Database::quoteIdent(def.name), qcols.join(", "), marks.join(", ")));
    foreach (const QVariantList &row, r.rows) {
        for (int c = 0; c < titles.size(); ++c) {
            QVariant v = Importer::convertValue(row.value(c), types.value(c));
            q.bindValue(c, v);
        }
        if (!q.exec()) { QString e = q.lastError().text(); con.rollback(); return fail(e); }
    }
    QSqlQuery s(con);
    s.prepare(QStringLiteral("INSERT OR REPLACE INTO _sgab_sheets (name, definition, built_at, rows) VALUES (?, ?, ?, ?)"));
    s.addBindValue(def.name);
    s.addBindValue(QString::fromUtf8(QJsonDocument(def.toJson()).toJson(QJsonDocument::Compact)));
    s.addBindValue(QDateTime::currentDateTime().toString(Qt::ISODate));
    s.addBindValue(r.rows.size());
    s.exec();
    con.commit();
    db.notifyChanged(def.name);
    return r.rows.size();
}

int rebuild(Database &db, const QString &name, QString *error)
{
    bool found = false;
    SheetDefinition d = definition(db, name, &found);
    if (!found) { if (error) *error = QStringLiteral("No custom sheet named '%1'").arg(name); return -1; }
    return build(db, d, error);
}

int rebuildAll(Database &db, QStringList *errors)
{
    int ok = 0;
    // sheets can use other custom sheets: repeat until nothing changes (max 5 passes)
    QList<SheetDefinition> defs = definitions(db);
    for (int pass = 0; pass < 2; ++pass) {
        ok = 0;
        if (errors) errors->clear();
        foreach (const SheetDefinition &d, defs) {
            QString e;
            if (build(db, d, &e) >= 0) ++ok;
            else if (errors) *errors << d.name + ": " + e;
        }
    }
    return ok;
}

bool removeDefinition(Database &db, const QString &name, bool drop)
{
    ensureStore(db);
    bool found = false;
    definition(db, name, &found);
    if (!found) return false;
    db.query(QStringLiteral("DELETE FROM _sgab_sheets WHERE name = ?"), QVariantList() << name);
    if (drop) db.dropTable(name);
    db.notifyChanged(name);
    return true;
}

} // namespace SheetBuilder
