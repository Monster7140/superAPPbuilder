#pragma once
// Changes to the structure of a table: create, copy, add / rename / remove / convert columns.
// Works with every SQLite version Qt 5.7 - 5.15 ships: where ALTER TABLE cannot do it, the table is
// copied inside a transaction (rows, keys, row ids and indexes are kept).
#include "database.h"

namespace TableTools {

// Text, Number, Whole number, Date, Date and time, Yes / No  <->  TEXT, REAL, INTEGER, DATE, DATETIME, BOOLEAN
QStringList typeNames();
QString sqlType(const QString &typeName);
QString typeName(const QString &sqlType);
QString cleanName(const QString &name, const QStringList &taken = QStringList());   // a valid, free name

bool createTable(Database &db, const QString &table, const QList<ColumnDef> &columns, QString *error = 0);
bool copyTable(Database &db, const QString &from, const QString &to, QString *error = 0);
bool addColumn(Database &db, const QString &table, const QString &column, const QString &type, QString *error = 0);
bool renameColumn(Database &db, const QString &table, const QString &from, const QString &to, QString *error = 0);
bool removeColumn(Database &db, const QString &table, const QString &column, QString *error = 0);
bool changeType(Database &db, const QString &table, const QString &column, const QString &type, QString *error = 0);

} // namespace TableTools
