#pragma once
#include <QObject>
#include <QSqlDatabase>
#include <QStringList>
#include <QVariant>
#include <QVector>

struct QueryResult {
    QStringList columns;
    QVector<QVariantList> rows;
    QString error;
    int affected = 0;
    QVariant lastInsertId;
    bool ok() const { return error.isEmpty(); }
    QVariantList toMaps() const;        // [{col: value, ...}, ...]
    QVariantList toArrays() const;      // [[v, v, ...], ...]
};

struct ColumnDef {
    QString name;
    QString type;
    bool primaryKey = false;
};

// SQLite wrapper used by the IDE, the runtime, the script API and the importer.
// Every connection gets a unique Qt connection name, so several Database objects
// can safely point at the same file (designer + running app).
class Database : public QObject {
    Q_OBJECT
public:
    explicit Database(QObject *parent = 0);
    ~Database();

    bool open(const QString &path);   // ":memory:" is allowed
    void close();
    bool isOpen() const;
    QString path() const { return m_path; }
    QSqlDatabase connection() const;
    QString lastError() const { return m_lastError; }

    QStringList tables() const;                     // user tables (internal _sgab_* hidden)
    bool hasTable(const QString &table) const;
    QList<ColumnDef> columns(const QString &table) const;
    QStringList columnNames(const QString &table, bool includeInternal = false) const;
    qint64 rowCount(const QString &table) const;

    QueryResult query(const QString &sql, const QVariantList &params = QVariantList());
    QueryResult exec(const QString &sql, const QVariantList &params = QVariantList());   // emits dataChanged
    QVariant scalar(const QString &sql, const QVariantList &params = QVariantList());
    bool execScript(const QString &sql, QString *error = 0);   // several ';'-separated statements

    QVariant insertRow(const QString &table, const QVariantMap &values);
    int updateRows(const QString &table, const QVariantMap &values, const QString &where, const QVariantList &params = QVariantList());
    int deleteRows(const QString &table, const QString &where, const QVariantList &params = QVariantList());
    bool dropTable(const QString &table);
    bool renameTable(const QString &from, const QString &to);

    // Nested transactions join the outer one. dataChanged is held back while one is open, so a
    // script that writes a thousand rows between begin() and commit() refreshes the forms once.
    bool transaction();
    bool commit();
    bool rollback();
    bool inTransaction() const { return m_txDepth > 0; }

    // Source tracking for Excel round-trips.
    void recordSource(const QString &table, const QString &file, const QString &sheet, int headerRow, int rows);
    QVariantList sources() const;   // [{table, file, sheet, header_row, rows, imported_at}]

    static QString quoteIdent(const QString &ident);
    static bool isReadOnlySql(const QString &sql);

    void notifyChanged(const QString &table = QString()) { if (m_txDepth == 0) emit dataChanged(table); }

signals:
    void dataChanged(const QString &table);   // empty = unknown/all

private:
    QString m_connName;
    QString m_path;
    QString m_lastError;
    int m_txDepth = 0;
};
