#pragma once
// Column settings, conditional formatting rules and filter conditions of the Data Grid, kept as
// short readable text so they can be edited in the property editor, in layout code and by scripts:
//
//   columnSettings       Amount | title=Total amount | format=$#,##0.00 | total=sum | width=120
//                        Status | list=Open, Paid, Late | required
//                        Total  | formula==[Quantity] * [Unit_Price]
//   conditionalFormats   Amount > 1000 : green bold
//                        Amount : bar #3B5BDB
//                        =[Amount] < [Target] : row red
#include "xlsx.h"
#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>

struct GridColumn {
    QString name;
    QString title;
    QString type;        // text, number, checkbox, date, progress, stars, link, badge ("" = automatic)
    QString format;      // Excel number format or a friendly name (NumberFormat::resolve)
    QString align;       // left, center, right ("" = automatic)
    QString total;       // sum, avg, count, min, max, distinct
    QString formula;     // calculated column: [Qty] * [Price]; the result is saved in the table
    QString list;        // drop-down choices "Open, Paid, Late"
    QString listFrom;    // drop-down choices from the database: Table.Column
    QString minimum, maximum, pattern, message;
    int maxLength = 0;
    int width = 0;
    bool hidden = false, readOnly = false, required = false, unique = false;

    bool hasSettings() const;
    QString toText() const;
    static GridColumn fromText(const QString &line);
    // One setting by name ("format", "hidden"...); false when there is no such setting.
    bool set(const QString &key, const QVariant &value);
    QVariant get(const QString &key) const;
    static QStringList keys();

    static QList<GridColumn> parse(const QString &text);
    static QString join(const QList<GridColumn> &columns);
};

// A comparison used by the column filters and by conditional formatting.
struct GridCondition {
    QString op;          // = <> > >= < <= between, contains, not contains, starts, ends, blank, not blank,
                         // top, bottom, above average, below average, duplicate, unique, last days, this month
    QString a, b;

    // SQL for the condition. source is a quoted table or a "(query)", used by top / average / duplicate.
    QString toSql(const QString &column, const QString &source, bool dateColumn = false) const;
    // Reads "> 1000", "between 1 and 5", "contains north", "is blank", "top 10", "above average".
    static bool parse(const QString &text, GridCondition *out);
    static QList<QPair<QString, QString> > operators(bool numeric);   // (op, label) for the filter menu
    static int operands(const QString &op);
};

struct GridFilter {
    bool useValues = false;
    QStringList values;       // ticked values (as SQLite text)
    bool blanks = false;      // (Blanks) is ticked
    GridCondition condition;  // used when op is not empty
    bool active() const { return useValues || !condition.op.isEmpty(); }
    QString toSql(const QString &column, const QString &source, bool dateColumn = false) const;
};

struct GridRule {
    enum Kind { Style, Bar, Scale, Icons };
    QString text;
    QString column;           // empty for a formula rule
    QString formula;
    GridCondition condition;
    Kind kind = Style;
    bool wholeRow = false;
    CellStyle style;
    QList<QColor> colors;     // bar: 1, scale: 2-3
    QString error;

    static GridRule parse(const QString &line, const QStringList &columns);
    static QList<GridRule> parseAll(const QString &text, const QStringList &columns);
    // Named looks: red, green, yellow, blue, orange, purple, gray -> background and text colour
    static bool namedStyle(const QString &name, CellStyle *style);
};
