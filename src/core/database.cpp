#include "database.h"
#include <QAtomicInt>
#include <QDateTime>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>

static QAtomicInt g_connCounter(0);

QVariantList QueryResult::toMaps() const
{
    QVariantList out;
    foreach (const QVariantList &row, rows) {
        QVariantMap m;
        for (int c = 0; c < columns.size() && c < row.size(); ++c) m.insert(columns.at(c), row.at(c));
        out << m;
    }
    return out;
}

QVariantList QueryResult::toArrays() const
{
    QVariantList out;
    foreach (const QVariantList &row, rows) out << QVariant(row);
    return out;
}

Database::Database(QObject *parent) : QObject(parent)
{
    m_connName = QStringLiteral("sgab_%1").arg(g_connCounter.fetchAndAddRelaxed(1));
}

Database::~Database()
{
    close();
}

bool Database::open(const QString &path)
{
    close();
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connName);
        db.setDatabaseName(path);
        if (!db.open()) {
            m_lastError = db.lastError().text();
            return false;
        }
        QSqlQuery q(db);
        q.exec(QStringLiteral("PRAGMA foreign_keys = ON"));
        q.exec(QStringLiteral("PRAGMA busy_timeout = 5000"));
        q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS _sgab_sources (table_name TEXT PRIMARY KEY, file TEXT, sheet TEXT, header_row INTEGER, rows INTEGER, imported_at TEXT)"));
    }
    m_path = path;
    return true;
}

void Database::close()
{
    if (QSqlDatabase::contains(m_connName)) {
        {
            QSqlDatabase db = QSqlDatabase::database(m_connName, false);
            if (db.isOpen()) db.close();
        }
        QSqlDatabase::removeDatabase(m_connName);
    }
    m_path.clear();
    m_txDepth = 0;
}

bool Database::isOpen() const
{
    return QSqlDatabase::contains(m_connName) && QSqlDatabase::database(m_connName, false).isOpen();
}

QSqlDatabase Database::connection() const
{
    return QSqlDatabase::database(m_connName, false);
}

QStringList Database::tables() const
{
    QStringList out;
    if (!isOpen()) return out;
    QSqlQuery q(connection());
    q.exec(QStringLiteral("SELECT name FROM sqlite_master WHERE type IN ('table','view') AND name NOT LIKE 'sqlite_%' AND name NOT LIKE '\\_sgab\\_%' ESCAPE '\\' ORDER BY name COLLATE NOCASE"));
    while (q.next()) out << q.value(0).toString();
    return out;
}

bool Database::hasTable(const QString &table) const
{
    if (!isOpen()) return false;
    QSqlQuery q(connection());
    q.prepare(QStringLiteral("SELECT 1 FROM sqlite_master WHERE type IN ('table','view') AND lower(name) = lower(?)"));
    q.addBindValue(table);
    return q.exec() && q.next();
}

QList<ColumnDef> Database::columns(const QString &table) const
{
    QList<ColumnDef> out;
    if (!isOpen()) return out;
    QSqlQuery q(connection());
    q.exec(QStringLiteral("PRAGMA table_info(%1)").arg(quoteIdent(table)));
    while (q.next()) {
        ColumnDef c;
        c.name = q.value(1).toString();
        c.type = q.value(2).toString();
        c.primaryKey = q.value(5).toInt() > 0;
        out << c;
    }
    return out;
}

QStringList Database::columnNames(const QString &table, bool includeInternal) const
{
    QStringList out;
    foreach (const ColumnDef &c, columns(table))
        if (includeInternal || c.name != QLatin1String("_id")) out << c.name;
    return out;
}

qint64 Database::rowCount(const QString &table) const
{
    QSqlQuery q(connection());
    if (q.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(quoteIdent(table))) && q.next()) return q.value(0).toLongLong();
    return 0;
}

static QVariant normalizeParam(const QVariant &v)
{
    if (v.type() == QVariant::Date) return v.toDate().toString(Qt::ISODate);
    if (v.type() == QVariant::DateTime) return v.toDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    if (v.type() == QVariant::Bool) return v.toBool() ? 1 : 0;
    if (v.type() == QVariant::List || v.type() == QVariant::Map) return v.toString();
    return v;
}

QueryResult Database::query(const QString &sql, const QVariantList &params)
{
    QueryResult r;
    if (!isOpen()) { r.error = QStringLiteral("Database is not open"); return r; }
    QSqlQuery q(connection());
    q.setForwardOnly(true);
    if (!q.prepare(sql)) {
        r.error = q.lastError().text();
        m_lastError = r.error;
        return r;
    }
    foreach (const QVariant &p, params) q.addBindValue(normalizeParam(p));
    if (!q.exec()) {
        r.error = q.lastError().text();
        m_lastError = r.error;
        return r;
    }
    QSqlRecord rec = q.record();
    for (int i = 0; i < rec.count(); ++i) r.columns << rec.fieldName(i);
    while (q.next()) {
        QVariantList row;
        for (int i = 0; i < rec.count(); ++i) row << q.value(i);
        r.rows << row;
    }
    r.affected = q.numRowsAffected();
    r.lastInsertId = q.lastInsertId();
    return r;
}

static QString firstTableOf(const QString &sql)
{
    static const QRegularExpression re(QStringLiteral("^\\s*(?:insert\\s+(?:or\\s+\\w+\\s+)?into|update(?:\\s+or\\s+\\w+)?|delete\\s+from|drop\\s+table(?:\\s+if\\s+exists)?|alter\\s+table|create\\s+table(?:\\s+if\\s+not\\s+exists)?)\\s+[\"'`\\[]?([\\w ]+?)[\"'`\\]]?[\\s(]"),
                                       QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch m = re.match(sql + ' ');
    return m.hasMatch() ? m.captured(1) : QString();
}

QueryResult Database::exec(const QString &sql, const QVariantList &params)
{
    QueryResult r = query(sql, params);
    if (r.ok() && !isReadOnlySql(sql)) notifyChanged(firstTableOf(sql));
    return r;
}

QVariant Database::scalar(const QString &sql, const QVariantList &params)
{
    QueryResult r = query(sql, params);
    if (!r.ok() || r.rows.isEmpty() || r.rows.first().isEmpty()) return QVariant();
    return r.rows.first().first();
}

bool Database::execScript(const QString &sql, QString *error)
{
    // Split on ';' outside quotes.
    QStringList stmts;
    QString cur;
    QChar quote;
    for (int i = 0; i < sql.size(); ++i) {
        QChar c = sql.at(i);
        if (!quote.isNull()) { if (c == quote) quote = QChar(); }
        else if (c == '\'' || c == '"') quote = c;
        else if (c == ';') { stmts << cur; cur.clear(); continue; }
        cur += c;
    }
    stmts << cur;
    bool changed = false;
    foreach (const QString &s, stmts) {
        if (s.trimmed().isEmpty()) continue;
        QueryResult r = query(s);
        if (!r.ok()) {
            if (error) *error = r.error;
            if (changed) notifyChanged(QString());
            return false;
        }
        if (!isReadOnlySql(s)) changed = true;
    }
    if (changed) notifyChanged(QString());
    return true;
}

QVariant Database::insertRow(const QString &table, const QVariantMap &values)
{
    QStringList cols, marks;
    QVariantList params;
    for (QVariantMap::const_iterator it = values.constBegin(); it != values.constEnd(); ++it) {
        cols << quoteIdent(it.key());
        marks << QStringLiteral("?");
        params << it.value();
    }
    QString sql = cols.isEmpty() ? QStringLiteral("INSERT INTO %1 DEFAULT VALUES").arg(quoteIdent(table))
                                 : QStringLiteral("INSERT INTO %1 (%2) VALUES (%3)").arg(quoteIdent(table), cols.join(", "), marks.join(", "));
    QueryResult r = query(sql, params);
    if (!r.ok()) return QVariant();
    notifyChanged(table);
    return r.lastInsertId;
}

int Database::updateRows(const QString &table, const QVariantMap &values, const QString &where, const QVariantList &params)
{
    QStringList sets;
    QVariantList all;
    for (QVariantMap::const_iterator it = values.constBegin(); it != values.constEnd(); ++it) {
        sets << QStringLiteral("%1 = ?").arg(quoteIdent(it.key()));
        all << it.value();
    }
    all << params;
    QString sql = QStringLiteral("UPDATE %1 SET %2").arg(quoteIdent(table), sets.join(", "));
    if (!where.trimmed().isEmpty()) sql += QStringLiteral(" WHERE ") + where;
    QueryResult r = query(sql, all);
    if (!r.ok()) return -1;
    notifyChanged(table);
    return r.affected;
}

int Database::deleteRows(const QString &table, const QString &where, const QVariantList &params)
{
    QString sql = QStringLiteral("DELETE FROM %1").arg(quoteIdent(table));
    if (!where.trimmed().isEmpty()) sql += QStringLiteral(" WHERE ") + where;
    QueryResult r = query(sql, params);
    if (!r.ok()) return -1;
    notifyChanged(table);
    return r.affected;
}

bool Database::dropTable(const QString &table)
{
    QueryResult r = query(QStringLiteral("DROP TABLE IF EXISTS %1").arg(quoteIdent(table)));
    query(QStringLiteral("DELETE FROM _sgab_sources WHERE table_name = ?"), QVariantList() << table);
    if (r.ok()) notifyChanged(table);
    return r.ok();
}

bool Database::renameTable(const QString &from, const QString &to)
{
    QueryResult r = query(QStringLiteral("ALTER TABLE %1 RENAME TO %2").arg(quoteIdent(from), quoteIdent(to)));
    query(QStringLiteral("UPDATE _sgab_sources SET table_name = ? WHERE table_name = ?"), QVariantList() << to << from);
    if (r.ok()) notifyChanged(QString());
    return r.ok();
}

bool Database::transaction()
{
    if (m_txDepth > 0) { ++m_txDepth; return true; }
    if (!connection().transaction()) return false;
    m_txDepth = 1;
    return true;
}

bool Database::commit()
{
    if (m_txDepth > 1) { --m_txDepth; return true; }
    const bool ok = connection().commit();
    if (ok) m_txDepth = 0;   // after a failed commit the transaction is still open and can be rolled back
    return ok;
}

bool Database::rollback()
{
    m_txDepth = 0;
    return connection().rollback();
}

void Database::recordSource(const QString &table, const QString &file, const QString &sheet, int headerRow, int rows)
{
    query(QStringLiteral("INSERT OR REPLACE INTO _sgab_sources (table_name, file, sheet, header_row, rows, imported_at) VALUES (?,?,?,?,?,?)"),
          QVariantList() << table << file << sheet << headerRow << rows << QDateTime::currentDateTime().toString(Qt::ISODate));
}

QVariantList Database::sources() const
{
    QVariantList out;
    QSqlQuery q(connection());
    q.exec(QStringLiteral("SELECT table_name, file, sheet, header_row, rows, imported_at FROM _sgab_sources ORDER BY file, table_name"));
    while (q.next()) {
        QVariantMap m;
        m["table"] = q.value(0);
        m["file"] = q.value(1);
        m["sheet"] = q.value(2);
        m["header_row"] = q.value(3);
        m["rows"] = q.value(4);
        m["imported_at"] = q.value(5);
        out << m;
    }
    return out;
}

QString Database::quoteIdent(const QString &ident)
{
    return '"' + QString(ident).replace("\"", "\"\"") + '"';
}

bool Database::isReadOnlySql(const QString &sql)
{
    QString s = sql.trimmed().toLower();
    while (s.startsWith(QLatin1String("--"))) {
        int nl = s.indexOf('\n');
        s = nl < 0 ? QString() : s.mid(nl + 1).trimmed();
    }
    return s.startsWith(QLatin1String("select")) || s.startsWith(QLatin1String("with")) || s.startsWith(QLatin1String("pragma")) || s.startsWith(QLatin1String("explain"));
}
