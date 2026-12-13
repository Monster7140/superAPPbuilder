#pragma once
#include "database.h"
#include "xlsx.h"

struct ImportOptions {
    int headerRow = -1;          // 0-based; -1 = auto-detect
    QString tableName;           // empty = derived from sheet name
    bool replace = true;         // false = append (adds missing columns)
    bool addIdColumn = true;     // adds "_id INTEGER PRIMARY KEY" for reliable editing
};

struct ImportResult {
    QString table;
    QString sheet;
    int rows = 0;
    int headerRow = 0;
    QStringList columns;
    QStringList types;           // INTEGER / REAL / DATE / DATETIME / TEXT
    QString error;
    bool ok() const { return error.isEmpty(); }
};

// Turns arbitrary, user-defined Excel sheets into clean SQLite tables:
// header row detection (title rows / blank rows above the header are skipped),
// unique sanitized column names, per-column type inference, numeric text
// ("1,234.50", "45%", "$12") conversion and source tracking for export back to Excel.
namespace Importer {

int detectHeaderRow(const SheetData &sheet);
QString sanitizeName(const QString &name, const QString &fallback = QStringLiteral("col"));
QStringList makeColumnNames(const QVariantList &headerCells, int columnCount);
QString inferType(const QVector<QVariant> &values);
QVariant convertValue(const QVariant &v, const QString &type);
bool parseNumber(const QString &text, double &out);

ImportResult importSheet(Database &db, const SheetData &sheet, const ImportOptions &opts, const QString &sourceFile = QString());
QList<ImportResult> importFile(Database &db, const QString &path, const QStringList &onlySheets = QStringList(),
                               const QString &tablePrefix = QString(), bool replace = true, QString *error = 0);

// Reads .xlsx / .csv / .tsv / .txt into workbook form.
bool readAny(const QString &path, WorkbookData &out, QString *error = 0);

// Table/query -> sheet (header row + data, "_id" omitted, DATE columns restored as dates).
SheetData tableToSheet(Database &db, const QString &table, const QString &sheetName = QString());
SheetData queryToSheet(Database &db, const QString &sql, const QString &sheetName, QString *error = 0);
bool exportTables(Database &db, const QStringList &tables, const QString &path, QString *error = 0);
// Re-creates the original workbook (same sheet names) from the tables imported from `sourceFile`.
bool exportSource(Database &db, const QString &sourceFile, const QString &path, QString *error = 0);

} // namespace Importer
