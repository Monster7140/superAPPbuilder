#include "tabletools.h"
#include <QCoreApplication>
#include <QHash>
#include <QRegExp>

namespace TableTools {

namespace {

bool fail(QString *error, const QString &text) { if (error) *error = text; return false; }

bool internalName(const QString &t) { return t.startsWith(QLatin1String("_sgab_"), Qt::CaseInsensitive) || t.startsWith(QLatin1String("sqlite_"), Qt::CaseInsensitive); }

bool checkTable(Database &db, const QString &t, QString *error)
{
    if (internalName(t) || !db.tables().contains(t, Qt::CaseInsensitive)) return fail(error, QStringLiteral("There is no table '%1'").arg(t));
    return true;
}

bool hasColumn(Database &db, const QString &t, const QString &c) { return db.columnNames(t, true).contains(c, Qt::CaseInsensitive); }

// Copies the table with other columns. renamed: old lower-case name -> new name, "" = dropped.
bool rebuild(Database &db, const QString &table, const QHash<QString, QString> &renamed, const QHash<QString, QString> &types, QString *error)
{
    const QString createSql = db.scalar(QStringLiteral("SELECT sql FROM sqlite_master WHERE type = 'table' AND name = ? COLLATE NOCASE"), QVariantList() << table).toString();
    if (createSql.contains(QRegExp(QStringLiteral("\\b(UNIQUE|CHECK|REFERENCES|GENERATED|WITHOUT)\\b"), Qt::CaseInsensitive)))
        return fail(error, QStringLiteral("'%1' has constraints that would be lost, so its columns cannot be changed here").arg(table));
    if (db.query(QStringLiteral("SELECT 1 FROM sqlite_master WHERE type = 'trigger' AND tbl_name = ? COLLATE NOCASE"), QVariantList() << table).rows.size() > 0)
        return fail(error, QStringLiteral("'%1' has triggers, so its columns cannot be changed here").arg(table));
    const QueryResult info = db.query(QStringLiteral("PRAGMA table_info(%1)").arg(Database::quoteIdent(table)));
    int keys = 0;
    foreach (const QVariantList &r, info.rows) if (r.value(5).toInt() > 0) ++keys;
    QStringList defs, from, to, keyList;
    bool rowKey = false;
    foreach (const QVariantList &r, info.rows) {
        const QString old = r.value(1).toString();
        const QString name = renamed.value(old.toLower(), old);
        if (name.isEmpty()) continue;
        const QString type = types.value(old.toLower(), r.value(2).toString());
        QString d = Database::quoteIdent(name) + ' ' + type;
        if (r.value(5).toInt() > 0) {
            if (keys == 1) {
                d += QStringLiteral(" PRIMARY KEY");
                if (type.compare(QLatin1String("INTEGER"), Qt::CaseInsensitive) == 0) {
                    rowKey = true;
                    if (createSql.contains(QLatin1String("AUTOINCREMENT"), Qt::CaseInsensitive)) d += QStringLiteral(" AUTOINCREMENT");
                }
            } else keyList << Database::quoteIdent(name);
        }
        if (r.value(3).toInt() > 0) d += QStringLiteral(" NOT NULL");
        if (!r.value(4).isNull()) d += QStringLiteral(" DEFAULT (") + r.value(4).toString() + ')';
        defs << d;
        QString src = Database::quoteIdent(old);
        if (types.contains(old.toLower())) {
            // text that is no number stays as it is instead of turning into 0
            const QString t = type.toUpper();
            if (t == QLatin1String("REAL") || t == QLatin1String("INTEGER"))
                src = QStringLiteral("CASE WHEN TRIM(%1) GLOB '*[0-9]*' AND TRIM(%1) NOT GLOB '*[^0-9.eE+-]*' THEN CAST(%1 AS %2) ELSE %1 END").arg(src, t == QLatin1String("INTEGER") ? QStringLiteral("NUMERIC") : t);
            else if (t == QLatin1String("TEXT")) src = QStringLiteral("CAST(%1 AS TEXT)").arg(src);
        }
        from << src;
        to << Database::quoteIdent(name);
    }
    if (!keyList.isEmpty()) defs << QStringLiteral("PRIMARY KEY (") + keyList.join(QStringLiteral(", ")) + ')';
    if (!rowKey) { from.prepend(QStringLiteral("rowid")); to.prepend(QStringLiteral("rowid")); }
    QStringList indexes;
    foreach (const QVariantList &r, db.query(QStringLiteral("SELECT sql FROM sqlite_master WHERE type = 'index' AND sql IS NOT NULL AND tbl_name = ? COLLATE NOCASE"), QVariantList() << table).rows) {
        // an index over a removed column goes away with it, one over a renamed column follows
        QString text = r.value(0).toString();
        const int bracket = text.indexOf('(');
        QString head = text.left(bracket), body = text.mid(bracket);
        bool usable = true;
        for (QHash<QString, QString>::const_iterator it = renamed.constBegin(); it != renamed.constEnd(); ++it) {
            const QRegExp name("[\"\\[`]?\\b" + QRegExp::escape(it.key()) + "\\b[\"\\]`]?", Qt::CaseInsensitive);
            if (!body.contains(name)) continue;
            if (it.value().isEmpty()) usable = false;
            else body.replace(name, Database::quoteIdent(it.value()));
        }
        if (usable) indexes << head + body;
    }
    const QString tmp = QStringLiteral("_sgab_rebuild");
    QStringList sql;
    sql << QStringLiteral("DROP TABLE IF EXISTS ") + tmp
        << QStringLiteral("CREATE TABLE ") + tmp + QStringLiteral(" (") + defs.join(QStringLiteral(", ")) + ')'
        << QStringLiteral("INSERT INTO ") + tmp + QStringLiteral(" (") + to.join(QStringLiteral(", ")) + QStringLiteral(") SELECT ") + from.join(QStringLiteral(", ")) + QStringLiteral(" FROM ") + Database::quoteIdent(table)
        << QStringLiteral("DROP TABLE ") + Database::quoteIdent(table)
        << QStringLiteral("ALTER TABLE ") + tmp + QStringLiteral(" RENAME TO ") + Database::quoteIdent(table);
    sql << indexes;
    if (!db.transaction()) return fail(error, db.lastError());
    foreach (const QString &s, sql) {
        const QueryResult r = db.query(s);
        if (!r.ok()) { db.rollback(); return fail(error, r.error); }
    }
    if (!db.commit()) { db.rollback(); return fail(error, QStringLiteral("The change could not be saved")); }
    db.notifyChanged(table);
    return true;
}

} // namespace

static const char *kTypes[][2] = {{"Text", "TEXT"}, {"Number", "REAL"}, {"Whole number", "INTEGER"}, {"Date", "DATE"}, {"Date and time", "DATETIME"}, {"Yes / No", "BOOLEAN"}, {0, 0}};

QStringList typeNames()
{
    QStringList l;
    for (int i = 0; kTypes[i][0]; ++i) l << QCoreApplication::translate("TableTools", kTypes[i][0]);
    return l;
}

QString sqlType(const QString &name)
{
    for (int i = 0; kTypes[i][0]; ++i)
        if (name.compare(QCoreApplication::translate("TableTools", kTypes[i][0]), Qt::CaseInsensitive) == 0 || name.compare(QLatin1String(kTypes[i][0]), Qt::CaseInsensitive) == 0
            || name.compare(QLatin1String(kTypes[i][1]), Qt::CaseInsensitive) == 0) return QLatin1String(kTypes[i][1]);
    return QStringLiteral("TEXT");
}

QString typeName(const QString &sql)
{
    for (int i = 0; kTypes[i][0]; ++i) if (sql.compare(QLatin1String(kTypes[i][1]), Qt::CaseInsensitive) == 0) return QCoreApplication::translate("TableTools", kTypes[i][0]);
    return sql;
}

QString cleanName(const QString &nameIn, const QStringList &taken)
{
    QString n;
    foreach (const QChar &c, nameIn.trimmed()) n += c.isLetterOrNumber() || c == '_' ? c : QChar('_');
    while (n.contains(QLatin1String("__"))) n.replace(QLatin1String("__"), QLatin1String("_"));
    if (n.isEmpty() || n == QLatin1String("_")) n = QStringLiteral("Column");
    if (n.at(0).isDigit()) n.prepend('_');
    if (internalName(n) || n.toLower() == QLatin1String("_id")) n = 'x' + n;
    QString out = n;
    for (int k = 2; taken.contains(out, Qt::CaseInsensitive); ++k) out = n + '_' + QString::number(k);
    return out;
}

bool createTable(Database &db, const QString &table, const QList<ColumnDef> &columns, QString *error)
{
    if (table.trimmed().isEmpty() || cleanName(table) != table) return fail(error, QStringLiteral("Use letters, digits and _ for the table name"));
    if (db.hasTable(table)) return fail(error, QStringLiteral("A table named '%1' already exists").arg(table));
    if (columns.isEmpty()) return fail(error, QStringLiteral("The table needs at least one column"));
    QStringList defs, seen;
    defs << QStringLiteral("\"_id\" INTEGER PRIMARY KEY AUTOINCREMENT");
    foreach (const ColumnDef &c, columns) {
        const QString n = cleanName(c.name, seen);
        seen << n;
        defs << Database::quoteIdent(n) + ' ' + sqlType(c.type);
    }
    const QueryResult r = db.query(QStringLiteral("CREATE TABLE %1 (").arg(Database::quoteIdent(table)) + defs.join(QStringLiteral(", ")) + ')');
    if (!r.ok()) return fail(error, r.error);
    db.notifyChanged(table);
    return true;
}

bool copyTable(Database &db, const QString &from, const QString &to, QString *error)
{
    if (!checkTable(db, from, error)) return false;
    QList<ColumnDef> cols;
    QStringList names;
    foreach (const ColumnDef &c, db.columns(from)) if (c.name != QLatin1String("_id")) { cols << c; names << Database::quoteIdent(c.name); }
    if (db.hasTable(to)) return fail(error, QStringLiteral("A table named '%1' already exists").arg(to));
    if (to.trimmed().isEmpty() || cleanName(to) != to) return fail(error, QStringLiteral("Use letters, digits and _ for the table name"));
    QStringList defs;
    defs << QStringLiteral("\"_id\" INTEGER PRIMARY KEY AUTOINCREMENT");
    foreach (const ColumnDef &c, cols) defs << Database::quoteIdent(c.name) + ' ' + c.type;
    if (!db.transaction()) return fail(error, db.lastError());
    QueryResult r = db.query(QStringLiteral("CREATE TABLE ") + Database::quoteIdent(to) + QStringLiteral(" (") + defs.join(QStringLiteral(", ")) + ')');
    if (r.ok()) r = db.query(QStringLiteral("INSERT INTO ") + Database::quoteIdent(to) + QStringLiteral(" (") + names.join(QStringLiteral(", ")) + QStringLiteral(") SELECT ")
                             + names.join(QStringLiteral(", ")) + QStringLiteral(" FROM ") + Database::quoteIdent(from) + QStringLiteral(" ORDER BY rowid"));
    if (!r.ok()) { db.rollback(); return fail(error, r.error); }
    db.commit();
    db.notifyChanged(to);
    return true;
}

bool addColumn(Database &db, const QString &table, const QString &column, const QString &type, QString *error)
{
    if (!checkTable(db, table, error)) return false;
    if (column.trimmed().isEmpty() || cleanName(column) != column) return fail(error, QStringLiteral("Use letters, digits and _ for the column name"));
    if (hasColumn(db, table, column)) return fail(error, QStringLiteral("'%1' already has a column '%2'").arg(table, column));
    const QueryResult r = db.query(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 ").arg(Database::quoteIdent(table), Database::quoteIdent(column)) + sqlType(type));
    if (!r.ok()) return fail(error, r.error);
    db.notifyChanged(table);
    return true;
}

bool renameColumn(Database &db, const QString &table, const QString &from, const QString &to, QString *error)
{
    if (!checkTable(db, table, error)) return false;
    if (!hasColumn(db, table, from) || from == QLatin1String("_id")) return fail(error, QStringLiteral("'%1' has no column '%2'").arg(table, from));
    if (to.trimmed().isEmpty() || cleanName(to) != to) return fail(error, QStringLiteral("Use letters, digits and _ for the column name"));
    if (from.compare(to, Qt::CaseInsensitive) != 0 && hasColumn(db, table, to)) return fail(error, QStringLiteral("'%1' already has a column '%2'").arg(table, to));
    QHash<QString, QString> h;
    h.insert(from.toLower(), to);
    return rebuild(db, table, h, QHash<QString, QString>(), error);
}

bool removeColumn(Database &db, const QString &table, const QString &column, QString *error)
{
    if (!checkTable(db, table, error)) return false;
    if (!hasColumn(db, table, column) || column == QLatin1String("_id")) return fail(error, QStringLiteral("'%1' has no column '%2'").arg(table, column));
    if (db.columnNames(table).size() < 2) return fail(error, QStringLiteral("A table needs at least one column"));
    QHash<QString, QString> h;
    h.insert(column.toLower(), QString());
    return rebuild(db, table, h, QHash<QString, QString>(), error);
}

bool changeType(Database &db, const QString &table, const QString &column, const QString &type, QString *error)
{
    if (!checkTable(db, table, error)) return false;
    if (!hasColumn(db, table, column) || column == QLatin1String("_id")) return fail(error, QStringLiteral("'%1' has no column '%2'").arg(table, column));
    QHash<QString, QString> t;
    t.insert(column.toLower(), sqlType(type));
    return rebuild(db, table, QHash<QString, QString>(), t, error);
}

} // namespace TableTools
