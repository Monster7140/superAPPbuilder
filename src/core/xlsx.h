#pragma once
// Excel .xlsx reader/writer (Office Open XML SpreadsheetML), no external dependencies.
#include <QHash>
#include <QMetaType>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QDateTime>
#include <QRect>
#include <QVariant>
#include <QVector>

// The look of one cell. An empty style is the workbook's default.
struct CellStyle {
    QString format;               // Excel number format, e.g. #,##0.00
    QString color, background;    // #RRGGBB
    QString align;                // left, center, right
    bool bold = false, italic = false, underline = false, wrap = false, border = false;
    bool isDefault() const { return key() == CellStyle().key(); }
    QString key() const
    {
        return format + QLatin1Char('\n') + color.toUpper() + QLatin1Char('\n') + background.toUpper() + QLatin1Char('\n') + align
               + QStringLiteral("\n%1%2%3%4%5").arg(int(bold)).arg(int(italic)).arg(int(underline)).arg(int(wrap)).arg(int(border));
    }
};

Q_DECLARE_METATYPE(CellStyle)

typedef QPair<int, int> CellPos;   // (row, column), 0-based

struct SheetData {
    QString name;
    QVector<QVariantList> rows;   // row-major; cells are QString, double, bool, QDate or QDateTime
    QList<QRect> merges;          // merged cell ranges (x = column, y = row), from <mergeCells>
    // Optional: filled when the workbook has them, written when present.
    QHash<CellPos, QString> formulas;   // without the leading '='; rows holds the calculated value
    QHash<CellPos, CellStyle> styles;
    QHash<int, double> columnWidths;    // in pixels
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
