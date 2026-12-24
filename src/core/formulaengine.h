#ifndef SGAB_FORMULAENGINE_H
#define SGAB_FORMULAENGINE_H
// Excel formulas: A1 references ($A$1, Sheet2!B3, 'My sheet'!A:A), operators and about 190 functions.
// Values are QVariant: double, QString, bool, QDate, QDateTime; errors are the texts #DIV/0!, #N/A, ...
#include "xlsx.h"

#include <QList>
#include <QMap>
#include <QPair>
#include <QRect>
#include <QSharedPointer>
#include <QSize>
#include <QStringList>
#include <QVariant>

struct FormulaNode;
typedef QSharedPointer<FormulaNode> FormulaNodePtr;

class FormulaEngine {
public:
    // Where the values that are not formulas come from.
    class Sheets {
    public:
        virtual ~Sheets() {}
        virtual int sheetIndex(const QString &name, int from) const = 0; // as seen by a formula on sheet `from`; -1 when unknown
        virtual QSize usedSize(int sheet) const = 0;                     // columns x rows
        virtual QVariant constant(int sheet, int row, int col) const = 0;
    };
    struct Change { int sheet; int row; int col; QVariant value; };

    explicit FormulaEngine(const Sheets *sheets) : m_sheets(sheets), m_depth(0) {}

    // Formulas are given and returned without the leading "=". A formula that uses something unknown
    // is kept with the value it has (cached), so a workbook opened from Excel never loses results.
    void setFormula(int sheet, int row, int col, const QString &formula, const QVariant &cached = QVariant());
    void removeFormula(int sheet, int row, int col);
    void removeSheet(int sheet);                                          // later sheets move down
    void clear() { m_cells.clear(); }
    QString formula(int sheet, int row, int col) const;                   // "" = no formula
    bool hasFormula(int sheet, int row, int col) const { return find(sheet, row, col) != 0; }
    QHash<CellPos, QString> formulas(int sheet) const;
    // Rewrites every formula after rows or columns were inserted (count > 0) or deleted (count < 0) at `at`.
    void moveCells(int sheet, const QString &sheetName, bool rows, int at, int count);

    void renameSheet(int sheet, const QString &before, const QString &now);

    QList<Change> recalculate();                                          // the formula cells whose value changed
    QVariant evaluate(const QString &formula, int sheet = 0, int row = 0, int col = 0);
    QVariant value(int sheet, int row, int col);

    static QString check(const QString &formula);                         // "" = understood, otherwise what is wrong
    static bool isError(const QVariant &v);
    static QStringList functions();
    static QString signature(const QString &function);                    // "SUMIF(range, criteria, [sum_range])"
    static QString shifted(const QString &formula, int rows, int cols);   // relative references, for copy and fill
    static QString adjusted(const QString &formula, bool sameSheet, const QString &sheetName, bool rows, int at, int count);
    // The spelling inside .xlsx files: newer functions carry a prefix there
    static QString toFile(const QString &formula);
    static QString fromFile(const QString &formula);
    static QList<QRect> references(const QString &formula);               // on the same sheet, for highlighting

private:
    friend struct FormulaCall;
    struct Cell {
        QString text;
        FormulaNodePtr root;
        QVariant value;
        int state;                                                        // 0 to do, 1 in work, 2 done
        QList<QPair<QString, QRect> > refs;
        Cell() : state(0) {}
    };
    typedef QSharedPointer<Cell> CellPtr;
    typedef QMap<int, QMap<int, CellPtr> > SheetCells;                    // column, row

    Cell *find(int sheet, int row, int col) const;
    void compute(Cell *c, int sheet, int row, int col);

    const Sheets *m_sheets;
    QMap<int, SheetCells> m_cells;
    QHash<QString, QHash<QString, int> > m_lookup;                        // exact matches in long columns
    int m_depth;
};

#endif
