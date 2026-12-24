#pragma once
#include "database.h"
#include "xlsx.h"

struct ImportOptions {
    int headerRow = -1;          // 0-based; -1 = auto-detect
    QString tableName;           // empty = derived from sheet name
    bool replace = true;         // false = append (adds missing columns)
    bool addIdColumn = true;     // adds "_id INTEGER PRIMARY KEY" for reliable editing
    // Flexible layouts
    QString range;               // e.g. "B4:H200" or "B4" (open-ended); empty = whole sheet
    int headerRows = 1;          // 2-3 for multi-row headers ("2024" over "Q1") -> "2024_Q1"; 0 = no header
    bool fillMerged = true;      // merged cells: copy the value into every cell of the merge
    bool skipEmptyColumns = true;// drop columns with no header and no data (anywhere, not only trailing)
    bool stopAtBlankRow = false; // the table ends at the first completely blank row (notes below the table)
    bool addSourceColumns = false; // adds _file and _sheet columns (useful when combining many sheets)
    QString sourceLabel;         // value written to _file (defaults to the file name)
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
// Applies range, merged-cell fill and empty-column removal (used by importSheet and previews).
SheetData prepareSheet(const SheetData &sheet, const ImportOptions &opts);
// Imports many sheets (from many files) into ONE table, appending rows and adding missing
// columns; _file/_sheet columns record where every row came from.
struct SheetRef { QString file; QString sheet; };
QList<ImportResult> importCombined(Database &db, const QList<SheetRef> &sheets, const QString &table, const ImportOptions &opts,
                                   QString *error = 0);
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
// By the file name: .csv and .tsv hold the first sheet, anything else is an Excel workbook
bool writeWorkbook(const QString &path, const WorkbookData &wb, QString *error = 0);
bool exportTables(Database &db, const QStringList &tables, const QString &path, QString *error = 0);
// Re-creates the original workbook (same sheet names) from the tables imported from `sourceFile`.
bool exportSource(Database &db, const QString &sourceFile, const QString &path, QString *error = 0);

} // namespace Importer
