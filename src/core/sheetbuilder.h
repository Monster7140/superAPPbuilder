#pragma once
// Custom sheets: the user designs a new sheet from imported Excel data (any tables, from any
// files and tabs): choose and order columns, join tables, add Excel-style formulas, filter,
// group, sort. The result is saved as a normal SQLite table (usable by every widget and by
// code, exportable to Excel) and the definition is kept in the database (_sgab_sheets), so the
// sheet can be rebuilt whenever its sources change - also inside exported apps.
#include "database.h"
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <functional>

struct SheetJoin {
    QString table;
    QString type = QStringLiteral("left");   // left | inner
    QString on;                              // "Rep = Name" (left column = joined column) or a formula
};

struct SheetColumn {
    QString title;
    QString expr;    // [Column], [Table.Column] or an Excel-style formula: =ROUND([Amount]*1.2, 2), =SUM([Amount]), =IF([Qty]>10,"Big","Small")
};

struct SheetDefinition {
    QString name;                 // output table
    QString from;                 // main table
    QList<SheetJoin> joins;
    QList<SheetColumn> columns;   // empty = every column of the main table
    QString filter;               // formula, e.g. [Region] = "North" AND [Amount] > 100
    QString sort;                 // "Total desc, Region"
    int limit = 0;
    bool distinct = false;

    QJsonObject toJson() const;
    static SheetDefinition fromJson(const QJsonObject &o);
    static SheetDefinition fromVariant(const QVariant &v);   // from a script object
};

namespace SheetBuilder {

// Excel-style formula -> SQLite expression. Supports [Col] / [Table.Col] references, "text", &,
// <>, IF, IFERROR, AND, OR, NOT, ROUND, ABS, INT, LEFT, RIGHT, MID, LEN, UPPER, LOWER, TRIM,
// CONCAT(ENATE), SUBSTITUTE, VALUE, TEXT, YEAR, MONTH, DAY, TODAY, NOW, ISBLANK, COALESCE,
// SUM, AVERAGE, COUNT, COUNTA, COUNTDISTINCT, MIN, MAX (aggregates group the other columns).
// A formula starting with "sql:" is passed through unchanged.
// resolve maps a column reference to a qualified SQL identifier (may be empty: quote as-is).
QString formulaToSql(const QString &formula, bool *aggregate = 0, QString *error = 0,
                     const std::function<QString(const QString &)> &resolve = std::function<QString(const QString &)>());

QString toSql(Database &db, const SheetDefinition &def, QString *error = 0);
QueryResult preview(Database &db, const SheetDefinition &def, int maxRows = 200, QString *error = 0);
// Builds (or rebuilds) the table and stores the definition. Returns the number of rows, -1 on error.
int build(Database &db, const SheetDefinition &def, QString *error = 0);
int rebuild(Database &db, const QString &name, QString *error = 0);
int rebuildAll(Database &db, QStringList *errors = 0);
QList<SheetDefinition> definitions(Database &db);
SheetDefinition definition(Database &db, const QString &name, bool *found = 0);
bool removeDefinition(Database &db, const QString &name, bool dropTable = false);

} // namespace SheetBuilder
