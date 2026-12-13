#pragma once
// Excel .xlsx reader/writer (Office Open XML SpreadsheetML), no external dependencies.
#include <QList>
#include <QString>
#include <QStringList>
#include <QDateTime>
#include <QRect>
#include <QVariant>
#include <QVector>

struct SheetData {
    QString name;
    QVector<QVariantList> rows;   // row-major; cells are QString, double, bool, QDate or QDateTime
    QList<QRect> merges;          // merged cell ranges (x = column, y = row), from <mergeCells>
    int columnCount() const;
    QVariant cell(int r, int c) const;
};

struct WorkbookData {
    QList<SheetData> sheets;
    QStringList sheetNames() const;
    const SheetData *sheet(const QString &name) const;
};

namespace Xlsx {

// Reads every worksheet of an .xlsx file (cached values; formulas are not re-evaluated).
bool read(const QString &path, WorkbookData &out, QString *error = 0);
bool readData(const QByteArray &bytes, WorkbookData &out, QString *error = 0);
QStringList sheetNames(const QString &path, QString *error = 0);

// Writes a workbook. The first row of each sheet is styled as a bold, frozen header
// when boldHeader is true.
bool write(const QString &path, const WorkbookData &wb, bool boldHeader = true, QString *error = 0);

// Column helpers: 0 -> "A", 27 -> "AB"; and "AB12" -> (row 11, col 27).
QString columnName(int col);
bool parseCellRef(const QString &ref, int &row, int &col);
double toSerial(const QDateTime &dt);
QDateTime fromSerial(double serial, bool date1904 = false);

} // namespace Xlsx
