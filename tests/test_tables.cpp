// Tables like Excel: the formula engine, the Spreadsheet, the Data Grid (filters, totals, formats,
// calculated columns, validation, undo, copy and paste) and the Table Manager. Runs headless.

#include "datagrid.h"
#include "database.h"
#include "databinder.h"
#include "extrawidgets.h"
#include "formulaengine.h"
#include "gridcolumns.h"
#include "importer.h"
#include "numberformat.h"
#include "project.h"
#include "runtime.h"
#include "scripthost.h"
#include "tablemanager.h"
#include "tabletools.h"
#include "widgetfactory.h"
#include "widgetregistry.h"

#include <QApplication>
#include <QClipboard>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QTemporaryDir>
#include <QtTest>

static WidgetItem item(const QString &type, const QString &name, const QRect &geo, const QVariantMap &props = QVariantMap())
{
    WidgetItem w;
    w.id = Project::newId();
    w.type = type;
    w.name = name;
    w.geometry = geo;
    if (const WidgetType *t = WidgetRegistry::instance().type(type)) w.props = t->defaults();
    for (QVariantMap::const_iterator it = props.constBegin(); it != props.constEnd(); ++it) w.props.insert(it.key(), it.value());
    return w;
}

// A small sheet for the engine
class Sample : public FormulaEngine::Sheets {
public:
    QHash<QString, QVariant> cells;      // "0:A1"
    int sheetIndex(const QString &n, int) const override { return n == "Data" ? 0 : n == "My sheet" ? 1 : -1; }
    QSize usedSize(int) const override { return QSize(12, 60); }
    QVariant constant(int s, int r, int c) const override { return cells.value(QString("%1:%2%3").arg(s).arg(Xlsx::columnName(c)).arg(r + 1)); }
};

class TestTables : public QObject {
    Q_OBJECT
    QTemporaryDir m_tmp;
    QList<AppRuntime *> m_running;

    AppRuntime *run(const QList<WidgetItem> &widgets, const QString &script = QString())
    {
        static int n = 0;
        Project p = Project::createDefault();
        p.database = m_tmp.filePath(QStringLiteral("app%1.db").arg(++n));
        {
            Database db;
            db.open(p.database);
            db.exec("CREATE TABLE Orders (_id INTEGER PRIMARY KEY, Customer TEXT, Region TEXT, Qty INTEGER, Price REAL, Total REAL, Ordered DATE, Paid BOOLEAN)");
            const char *rows[] = { "'Ann','North',2,10.5,NULL,'2024-01-05',1", "'Bob','South',5,3,NULL,'2024-02-10',0", "'Cid','North',1,100,NULL,'2024-02-11',1",
                                   "'Dee','West',10,2.5,NULL,'2024-03-01',0", "'Eve',NULL,4,20,NULL,'2023-12-31',1" };
            for (int i = 0; i < 5; ++i) db.exec(QString("INSERT INTO Orders (Customer, Region, Qty, Price, Total, Ordered, Paid) VALUES (%1)").arg(rows[i]));
        }
        FormModel &f = p.forms[0];
        f.widgets = widgets;
        if (!script.isEmpty()) { ScriptModule m; m.name = "main"; m.language = "javascript"; m.code = script; p.scripts = QList<ScriptModule>() << m; }
        AppRuntime *rt = new AppRuntime(p);
        m_running << rt;
        rt->setHeadless(true);
        if (!rt->start()) qWarning("start failed");
        return rt;
    }
    WidgetItem gridItem(const QVariantMap &more = QVariantMap())
    {
        QVariantMap p = more;
        p["bindTable"] = "Orders";
        return item("DataGrid", "grid", QRect(0, 0, 700, 300), p);
    }
    static QStringList columnText(DataGridView *g, const QString &col)
    {
        QStringList out;
        for (int r = 0; r < g->model()->rowCount(); ++r) out << NumberFormat::plain(g->cellValue(r, g->columnIndex(col)));
        return out;
    }

private slots:
    void cleanup() { qDeleteAll(m_running); m_running.clear(); }

    void formulas_data()
    {
        QTest::addColumn<QString>("formula");
        QTest::addColumn<QString>("result");
        const char *t[][2] = {
            { "1+2*3", "7" }, { "-2^2", "4" }, { "2^3^2", "64" }, { "10%", "0.1" }, { "(1+2)*3", "9" }, { "0.1+0.2=0.3", "TRUE" }, { "\"a\"&1&TRUE", "a1TRUE" },
            { "\"say \"\"hi\"\"\"", "say \"hi\"" }, { "\"abc\"=\"ABC\"", "TRUE" }, { "1/0", "#DIV/0!" }, { "\"x\"+1", "#VALUE!" }, { "\"3\"*2", "6" }, { "1<>2", "TRUE" },
            { "SUM(A1:A5)", "15" }, { "SUM(A1:A5,10,\"5\")", "30" }, { "AVERAGE(A1:A5)", "3" }, { "COUNT(A1:C5)", "10" }, { "COUNTA(B1:B6)", "5" }, { "COUNTBLANK(A1:A6)", "1" },
            { "MIN(A1:A5)&\"-\"&MAX(A1:A5)", "1-5" }, { "SUM(A:A)", "15" }, { "SUM(Data!A1:A2)", "3" }, { "'My sheet'!A1*2", "84" }, { "SUM(Missing!A1)", "#REF!" },
            { "SUMIF(B1:B5,\"North\",C1:C5)", "40" }, { "SUMIF(A1:A5,\">=3\")", "12" }, { "COUNTIF(B1:B5,\"n*\")", "2" }, { "COUNTIF(B1:B5,\"<>North\")", "3" },
            { "SUMIFS(C1:C5,B1:B5,\"North\",A1:A5,\">1\")", "30" }, { "COUNTIFS(A1:A5,\">1\",A1:A5,\"<5\")", "3" }, { "AVERAGEIF(B1:B5,\"North\",C1:C5)", "20" },
            { "MAXIFS(C1:C5,B1:B5,\"North\")", "30" }, { "MINIFS(C1:C5,B1:B5,\"North\")", "10" }, { "SUMPRODUCT(A1:A5,C1:C5)", "550" }, { "SUMPRODUCT((B1:B5=\"North\")*C1:C5)", "40" },
            { "IF(A1>0,\"yes\",\"no\")", "yes" }, { "IF(FALSE,1)", "FALSE" }, { "IFERROR(1/0,\"none\")", "none" }, { "IFS(A1=2,\"b\",A1=1,\"a\")", "a" }, { "SWITCH(A2,1,\"one\",2,\"two\",\"other\")", "two" },
            { "AND(A1=1,A2=2)", "TRUE" }, { "OR(FALSE,FALSE)", "FALSE" }, { "XOR(TRUE,TRUE,TRUE)", "TRUE" }, { "NOT(FALSE)", "TRUE" }, { "CHOOSE(2,\"a\",\"b\")", "b" },
            { "VLOOKUP(3,A1:C5,2,FALSE)", "North" }, { "VLOOKUP(3.5,A1:C5,3)", "30" }, { "VLOOKUP(9,A1:C5,2,FALSE)", "#N/A" }, { "INDEX(C1:C5,MATCH(\"West\",B1:B5,0))", "40" },
            { "MATCH(2.5,A1:A5)", "2" }, { "XLOOKUP(\"West\",B1:B5,A1:A5)", "4" }, { "XLOOKUP(\"Moon\",B1:B5,A1:A5,\"?\")", "?" }, { "HLOOKUP(1,A1:C2,2,FALSE)", "2" }, { "LOOKUP(4,A1:A5,B1:B5)", "West" },
            { "SUM(OFFSET(A1,1,0,2,1))", "5" }, { "INDIRECT(\"C\"&2)", "20" }, { "ROW(C7)", "7" }, { "COLUMNS(A:D)", "4" }, { "ADDRESS(2,3)", "$C$2" },
            { "ROUND(2.345,2)", "2.35" }, { "ROUND(1.005,2)", "1.01" }, { "ROUND(-2.5,0)", "-3" }, { "ROUND(1234,-2)", "1200" }, { "ROUNDUP(1.21,1)", "1.3" }, { "ROUNDDOWN(-1.29,1)", "-1.2" },
            { "INT(-1.5)", "-2" }, { "MOD(-3,5)", "2" }, { "MOD(5,0)", "#DIV/0!" }, { "SQRT(-1)", "#NUM!" }, { "CEILING(7,5)", "10" }, { "FLOOR(7,5)", "5" }, { "FACT(5)", "120" }, { "COMBIN(5,2)", "10" }, { "GCD(12,18)", "6" }, { "LCM(4,6)", "12" }, { "LOG(8,2)", "3" }, { "ROMAN(2024)", "MMXXIV" },
            { "LEFT(\"Hello\",2)&RIGHT(\"Hello\",1)&MID(\"Hello\",2,3)", "Heoell" }, { "LEN(\"abc\")", "3" }, { "TRIM(\"  a   b \")", "a b" }, { "PROPER(\"john o'neil\")", "John O'Neil" },
            { "FIND(\"l\",\"Hello\")", "3" }, { "SEARCH(\"L\",\"Hello\")", "3" }, { "SUBSTITUTE(\"a-b-c\",\"-\",\"+\",2)", "a-b+c" }, { "REPLACE(\"abcd\",2,2,\"X\")", "aXd" },
            { "TEXTJOIN(\", \",TRUE,B1:B6)", "North, South, North, West, East" }, { "TEXT(1234.5,\"#,##0.00\")", "1,234.50" }, { "TEXT(DATE(2024,3,5),\"dd/mm/yyyy\")", "05/03/2024" }, { "TEXT(0.256,\"0.0%\")", "25.6%" },
            { "VALUE(\"1,234.5\")", "1234.5" }, { "REPT(\"ab\",3)", "ababab" }, { "TEXTBEFORE(\"a@b.c\",\"@\")", "a" }, { "TEXTAFTER(\"a@b.c\",\"@\")", "b.c" },
            { "DATE(2024,2,30)", "2024-03-01" }, { "DATE(2024,1,31)+1", "2024-02-01" }, { "DATE(2024,3,1)-DATE(2024,2,1)", "29" }, { "YEAR(DATE(2024,5,6))", "2024" }, { "WEEKDAY(DATE(2024,12,24))", "3" },
            { "EDATE(DATE(2024,1,31),1)", "2024-02-29" }, { "EOMONTH(DATE(2024,1,15),0)", "2024-01-31" }, { "DATEDIF(DATE(2020,1,15),DATE(2024,3,1),\"Y\")", "4" }, { "NETWORKDAYS(DATE(2024,12,23),DATE(2024,12,31),DATE(2024,12,25))", "6" },
            { "WORKDAY(DATE(2024,12,20),1)", "2024-12-23" }, { "ISOWEEKNUM(DATE(2024,12,30))", "1" }, { "WEEKNUM(DATE(2024,1,7))", "2" }, { "HOUR(0.5)", "12" },
            { "ROUND(PMT(0.05/12,360,200000),2)", "-1073.64" }, { "ROUND(FV(0.06/12,10,-200,-500,1),2)", "2581.4" }, { "ROUND(PV(0.08/12,240,500),2)", "-59777.15" }, { "ROUND(NPER(0.01,-100,-1000,10000,1),2)", "59.67" },
            { "ROUND(RATE(48,-200,8000),5)", "0.0077" }, { "ROUND(NPV(0.1,-10000,3000,4200,6800),2)", "1188.44" }, { "ROUND(IRR({-70000,12000,15000,18000,21000,26000}),4)", "0.0866" },
            { "MEDIAN(1,2,3,4)", "2.5" }, { "ROUND(STDEV(2,4,4,4,5,5,7,9),4)", "2.1381" }, { "LARGE(A1:A5,2)", "4" }, { "RANK(4,A1:A5)", "2" }, { "PERCENTILE(A1:A5,0.25)", "2" }, { "MODE(1,2,2,3)", "2" },
            { "ROUND(CORREL(A1:A5,C1:C5),6)", "1" }, { "FORECAST(6,C1:C5,A1:A5)", "60" }, { "SUBTOTAL(9,A1:A5)", "15" }, { "SUM(FILTER(A1:A5,B1:B5=\"North\"))", "4" }, { "COUNTA(UNIQUE(B1:B5))", "4" }, { "INDEX(SORT(A1:A5,1,-1),1)", "5" },
            { "SUM(LEN(B1:B5))", "23" }, { "SUM({1,2;3,4})", "10" }, { "ISNUMBER(A1)&ISTEXT(B1)&ISBLANK(A9)&ISERROR(1/0)", "TRUETRUETRUETRUE" }, { "A9", "0" }, { "_xlfn.CONCAT(\"a\",\"b\")", "ab" }, { "SUM(1;2;3)", "6" },
            { "NOPE(1)", "#NAME?" }, { "1+", "#NAME?" }, { "#N/A", "#N/A" }, { "SUM(A1:A5,1/0)", "#DIV/0!" } };
        for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); ++i) QTest::newRow(t[i][0]) << QString::fromLatin1(t[i][0]) << QString::fromLatin1(t[i][1]);
    }
    void formulas()
    {
        QFETCH(QString, formula);
        QFETCH(QString, result);
        Sample s;
        const char *b[] = { "North", "South", "North", "West", "East" };
        for (int i = 1; i <= 5; ++i) {
            s.cells[QString("0:A%1").arg(i)] = double(i);
            s.cells[QString("0:B%1").arg(i)] = QString(b[i - 1]);
            s.cells[QString("0:C%1").arg(i)] = i * 10.0;
        }
        s.cells["1:A1"] = 42.0;
        FormulaEngine e(&s);
        const QVariant v = e.evaluate(formula);
        const QString text = v.type() == QVariant::Bool ? (v.toBool() ? "TRUE" : "FALSE") : v.type() == QVariant::Date ? v.toDate().toString(Qt::ISODate)
                           : v.type() == QVariant::Double ? QString::number(v.toDouble(), 'g', 12) : v.toString();
        QCOMPARE(text, result);
    }

    void referencesFollow()
    {
        QCOMPARE(FormulaEngine::shifted("A1+$B$2+C$3+$D4+SUM(A1:B2)", 1, 1), QString("B2+$B$2+D$3+$D5+SUM(B2:C3)"));
        QCOMPARE(FormulaEngine::shifted("A1", -1, 0), QString("#REF!"));
        QCOMPARE(FormulaEngine::shifted("\"A1\"&LOG10(A1)&'My sheet'!B2", 1, 0), QString("\"A1\"&LOG10(A2)&'My sheet'!B3"));
        QCOMPARE(FormulaEngine::adjusted("SUM(A1:A5)+A6", true, "S", true, 2, 2), QString("SUM(A1:A7)+A8"));
        QCOMPARE(FormulaEngine::adjusted("SUM(A1:A5)+A3", true, "S", true, 2, -1), QString("SUM(A1:A4)+#REF!"));
        QCOMPARE(FormulaEngine::adjusted("S!A5+A5", false, "S", true, 0, 1), QString("S!A6+A5"));
        QVERIFY(FormulaEngine::check("SUM(A1").contains(")"));
        QVERIFY(FormulaEngine::check("SUMM(A1)").contains("SUMM"));
        QVERIFY(FormulaEngine::functions().size() > 180);
        QCOMPARE(FormulaEngine::toFile("SUM(A1;XLOOKUP(1,A:A,B:B))"), QString("SUM(A1,_xlfn.XLOOKUP(1,A:A,B:B))"));
    }

    void longChainsAndCycles()
    {
        Sample s;
        s.cells["0:A1"] = 1.0;
        FormulaEngine e(&s);
        for (int r = 1; r < 20000; ++r) e.setFormula(0, r, 0, QString("A%1+1").arg(r));              // each needs the one above
        for (int r = 0; r < 20000; ++r) e.setFormula(0, r, 1, QString("B%1+1").arg(r + 2));          // each needs the one below
        e.setFormula(0, 0, 3, "D2");
        e.setFormula(0, 1, 3, "D1");
        e.setFormula(0, 2, 3, "D3+1");
        e.setFormula(0, 3, 3, "IFERROR(D1,7)");
        QElapsedTimer t;
        t.start();
        e.recalculate();
        QVERIFY2(t.elapsed() < 3000, qPrintable(QString::number(t.elapsed())));
        QCOMPARE(e.value(0, 19999, 0).toDouble(), 20000.0);
        QCOMPARE(e.value(0, 0, 1).toDouble(), 20000.0);
        QCOMPARE(e.value(0, 0, 3).toString(), QString("#CYCLE!"));
        QCOMPARE(e.value(0, 2, 3).toString(), QString("#CYCLE!"));
        QCOMPARE(e.value(0, 3, 3).toDouble(), 7.0);
    }

    void numberFormats_data()
    {
        QTest::addColumn<QVariant>("value");
        QTest::addColumn<QString>("pattern");
        QTest::addColumn<QString>("text");
        QTest::newRow("currency") << QVariant(-1234.5) << "$#,##0.00" << "-$1,234.50";
        QTest::newRow("brackets") << QVariant(-1234.5) << "$#,##0.00;[Red]($#,##0.00)" << "($1,234.50)";
        QTest::newRow("accounting") << QVariant(1234.5) << "_($* #,##0.00_);_($* \\(#,##0.00\\);_($* \"-\"??_);_(@_)" << "$1,234.50";
        QTest::newRow("percent") << QVariant(0.256) << "percent" << "25.6%";
        QTest::newRow("unit") << QVariant(5.0) << "0.0 \"kg\"" << "5.0 kg";
        QTest::newRow("thousands") << QVariant(1234567) << "thousands" << "1,234,567";
        QTest::newRow("date") << QVariant("2024-03-05") << "d mmm yyyy" << "5 Mar 2024";
        QTest::newRow("time") << QVariant("2024-03-05 14:05:00") << "hh:mm" << "14:05";
        QTest::newRow("text stays") << QVariant("abc") << "0.00" << "abc";
    }
    void numberFormats()
    {
        QFETCH(QVariant, value);
        QFETCH(QString, pattern);
        QFETCH(QString, text);
        QCOMPARE(NumberFormat::format(value, pattern).trimmed().replace("$ ", "$"), text);
    }

    // ------------------------------------------------------------ Spreadsheet
    void spreadsheetCalculates()
    {
        SpreadsheetWidget w;
        w.addSheet("Data", QVector<QVariantList>() << (QVariantList() << "Item" << "Qty" << "Price") << (QVariantList() << "Pen" << 3.0 << 2.0) << (QVariantList() << "Ink" << 4.0 << 5.0));
        QSignalSpy edited(&w, SIGNAL(cellEdited(int, int, int, QVariant)));
        w.edit(1, 3, "=B2*C2");
        QCOMPARE(w.cell(0, 1, 3).toDouble(), 6.0);
        QCOMPARE(w.formula(0, 1, 3), QString("=B2*C2"));
        QCOMPARE(edited.size(), 1);
        QCOMPARE(edited.last().at(3).toDouble(), 6.0);
        w.fillTo(QRect(3, 1, 1, 1), QRect(3, 1, 1, 2));
        QCOMPARE(w.formula(0, 2, 3), QString("=B3*C3"));
        QCOMPARE(w.cell(0, 2, 3).toDouble(), 20.0);
        w.select(QRect(3, 3, 1, 1));
        w.autoSum();
        QCOMPARE(w.formula(0, 3, 3), QString("=SUM(D2:D3)"));
        QCOMPARE(w.cell(0, 3, 3).toDouble(), 26.0);
        w.edit(1, 1, "10");
        QCOMPARE(w.cell(0, 3, 3).toDouble(), 40.0);
        QVERIFY(w.undo());
        QCOMPARE(w.cell(0, 3, 3).toDouble(), 26.0);
        QVERIFY(w.redo());
        QCOMPARE(w.cell(0, 3, 3).toDouble(), 40.0);
        // rows inserted and deleted
        w.select(QRect(0, 2, 1, 1));
        w.insertCells(true);
        QCOMPARE(w.formula(0, 4, 3), QString("=SUM(D2:D4)"));
        QCOMPARE(w.cell(0, 4, 3).toDouble(), 40.0);
        w.undo();
        QCOMPARE(w.formula(0, 3, 3), QString("=SUM(D2:D3)"));
        w.select(QRect(0, 2, 1, 1));
        w.removeCells(true);
        QCOMPARE(w.formula(0, 2, 3), QString("=SUM(D2:D2)"));
        QCOMPARE(w.cell(0, 2, 3).toDouble(), 20.0);
        w.undo();
        QCOMPARE(w.cell(0, 3, 3).toDouble(), 40.0);
        QCOMPARE(w.cell(0, 2, 0).toString(), QString("Ink"));
        // another sheet, and renaming it
        w.addSheet("Sum");
        w.setCell(1, 0, 0, "=Data!D4*2");
        QCOMPARE(w.cell(1, 0, 0).toDouble(), 80.0);
        QVERIFY(w.renameSheet(0, "All data"));
        QCOMPARE(w.formula(1, 0, 0), QString("='All data'!D4*2"));
        QCOMPARE(w.cell(1, 0, 0).toDouble(), 80.0);
        QVERIFY(!w.renameSheet(1, "all DATA"));
    }

    void spreadsheetTypingAndPasting()
    {
        SpreadsheetWidget w;
        w.addSheet("S");
        w.edit(0, 0, "12%");
        QCOMPARE(w.cell(0, 0, 0).toDouble(), 0.12);
        QCOMPARE(w.cellStyle(0, 0, 0).format, QString("0%"));
        w.edit(1, 0, "$1,200");
        QCOMPARE(w.cell(0, 1, 0).toDouble(), 1200.0);
        w.edit(2, 0, "'007");
        QCOMPARE(w.cell(0, 2, 0).toString(), QString("007"));
        w.edit(3, 0, "2024-05-06");
        QCOMPARE(w.cell(0, 3, 0).toDate(), QDate(2024, 5, 6));
        w.edit(4, 0, "2 pens");
        QCOMPARE(w.cell(0, 4, 0).toString(), QString("2 pens"));
        w.select(QRect(2, 0, 1, 1));
        w.pasteText("a\t1\r\n\"x\ty\"\t=D1+1\r\n");
        QCOMPARE(w.cell(0, 1, 2).toString(), QString("x\ty"));
        QCOMPARE(w.cell(0, 1, 3).toDouble(), 2.0);
        // copied inside the app: references move along
        w.select(QRect(3, 1, 1, 1));
        w.copy();
        w.select(QRect(3, 2, 1, 2));
        w.paste();
        QCOMPARE(w.formula(0, 3, 3), QString("=D3+1"));
        QCOMPARE(w.cell(0, 3, 3).toDouble(), 4.0);
        w.setStyle(SpreadsheetWidget::Bold, true);
        QVERIFY(w.cellStyle(0, 3, 3).bold);
        w.clearCells();
        QVERIFY(!w.cell(0, 3, 3).isValid());
        w.undo();
        QCOMPARE(w.cell(0, 3, 3).toDouble(), 4.0);
        // 1, 2 continues 3, 4
        w.edit(10, 0, "1");
        w.edit(11, 0, "2");
        w.fillTo(QRect(0, 10, 1, 2), QRect(0, 10, 1, 5));
        QCOMPARE(w.cell(0, 14, 0).toDouble(), 5.0);
        w.select(QRect(0, 10, 1, 5));
        w.sortRows(true);
        QCOMPARE(w.cell(0, 10, 0).toDouble(), 5.0);
        QVERIFY(w.findNext("2 pens"));
        QCOMPARE(w.selection().y(), 4);
    }

    void typingInsideTheSheet()
    {
        SpreadsheetWidget w;
        w.resize(700, 400);
        w.setShowFormulaBar(true);
        w.setShowToolbar(true);
        w.addSheet("S", QVector<QVariantList>() << (QVariantList() << 1.0 << 2.0));
        w.show();
        QTableWidget *t = w.findChild<QTableWidget *>();
        QVERIFY(t);
        t->setFocus();
        t->setCurrentCell(0, 2);
        QTest::keyClick(t, '=');
        QLineEdit *ed = t->viewport()->findChild<QLineEdit *>();
        QVERIFY(ed);
        QTest::keyClicks(ed, "A1+");
        QCOMPARE(ed->text(), QString("=A1+"));
        // a click on B1 adds it to the formula instead of ending it
        QTest::mouseClick(t->viewport(), Qt::LeftButton, Qt::NoModifier, t->visualItemRect(t->item(0, 1)).center());
        QCOMPARE(ed->text(), QString("=A1+B1"));
        QTest::keyClick(ed, Qt::Key_Return);
        QTRY_COMPARE(w.cell(0, 0, 2).toDouble(), 3.0);
        QTRY_COMPARE(t->currentRow(), 1);
        // the formula bar
        t->setCurrentCell(0, 2);
        QLineEdit *bar = 0;
        foreach (QLineEdit *l, w.findChildren<QLineEdit *>()) if (l->accessibleName() == "Formula") bar = l;
        QVERIFY(bar && bar->text() == "=A1+B1");
        bar->setFocus();
        QFocusEvent in(QEvent::FocusIn);
        QApplication::sendEvent(bar, &in);
        bar->setText("=SUM(A1:B1)*10");
        QTest::keyClick(bar, Qt::Key_Return);
        QCOMPARE(w.cell(0, 0, 2).toDouble(), 30.0);
        QTest::keyClick(t, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(w.cell(0, 0, 2).toDouble(), 3.0);
    }

    void workbookKeepsFormulasAndStyles()
    {
        const QString path = m_tmp.filePath("styled.xlsx");
        {
            SpreadsheetWidget w;
            w.addSheet("Budget", QVector<QVariantList>() << (QVariantList() << "Rent" << 1200.0) << (QVariantList() << "Food" << 450.5));
            w.setCell(0, 2, 1, "=SUM(B1:B2)");
            w.setCell(0, 3, 1, "=IF(B3>1000,\"over <budget>\",\"ok\")");
            w.setCell(0, 4, 1, "=XLOOKUP(\"Food\",A1:A2,B1:B2)");
            CellStyle s;
            s.format = "$#,##0.00";
            s.bold = true;
            s.background = "#FFF2B3";
            s.align = "center";
            w.setCellStyle(0, QRect(1, 2, 1, 1), s);
            w.addSheet("Other");
            w.setCell(1, 0, 0, "=Budget!B3/2");
            QString err;
            QVERIFY2(w.save(path, &err), qPrintable(err));
        }
        SpreadsheetWidget w;
        QVERIFY(w.load(QStringList() << path));
        QCOMPARE(w.formula(0, 2, 1), QString("=SUM(B1:B2)"));
        QCOMPARE(w.formula(0, 4, 1), QString("=XLOOKUP(\"Food\",A1:A2,B1:B2)"));
        QCOMPARE(w.cell(0, 2, 1).toDouble(), 1650.5);
        QCOMPARE(w.cell(0, 3, 1).toString(), QString("over <budget>"));
        QCOMPARE(w.cell(1, 0, 0).toDouble(), 825.25);
        const CellStyle s = w.cellStyle(0, 2, 1);
        QCOMPARE(s.format, QString("$#,##0.00"));
        QCOMPARE(s.background, QString("#FFF2B3"));
        QCOMPARE(s.align, QString("center"));
        QVERIFY(s.bold);
        w.edit(0, 1, "2000");
        QCOMPARE(w.cell(1, 0, 0).toDouble(), 1225.25);
        // imported as a table the results count, as before
        WorkbookData wb;
        QVERIFY(Xlsx::read(path, wb));
        QCOMPARE(wb.sheets.at(0).cell(2, 1).toDouble(), 1650.5);
    }

    // ------------------------------------------------------------ Data Grid
    void columnSettingsText()
    {
        const QList<GridColumn> c = GridColumn::parse("Amount | title=Total amount | format=$#,##0.00 | total=sum | width=120\nStatus | list=Open, Paid | required\nTotal | formula==[Qty] * [Price]\n");
        QCOMPARE(c.size(), 3);
        QCOMPARE(c.at(0).title, QString("Total amount"));
        QCOMPARE(c.at(0).width, 120);
        QVERIFY(c.at(1).required);
        QCOMPARE(c.at(1).list, QString("Open, Paid"));
        QVERIFY(c.at(2).formula.contains("[Qty] * [Price]"));
        QCOMPARE(GridColumn::join(GridColumn::parse(GridColumn::join(c))), GridColumn::join(c));
    }

    void gridFiltersSortsAndTotals()
    {
        QVariantMap p;
        p["columnSettings"] = "Price | format=$#,##0.00 | total=avg\nQty | total=sum\nTotal | formula==[Qty] * [Price] | total=sum\nCustomer | title=Client";
        p["showTotals"] = true;
        p["conditionalFormats"] = "Qty > 4 : green bold\nPrice : bar blue\nRegion = North : red row";
        AppRuntime *rt = run(QList<WidgetItem>() << gridItem(p));
        DataGridView *g = qobject_cast<DataGridView *>(rt->widget("grid"));
        QVERIFY(g);
        QVERIFY2(g->ruleErrors().isEmpty(), qPrintable(g->ruleErrors().join("; ")));
        const int qty = g->columnIndex("Qty"), price = g->columnIndex("Price"), total = g->columnIndex("Total");
        QCOMPARE(g->columnIndex("Client"), g->columnIndex("Customer"));
        QCOMPARE(g->total(qty).toDouble(), 22.0);
        QCOMPARE(g->displayText(0, price), QString("$10.50"));
        // calculated column is computed and stored
        QCOMPARE(columnText(g, "Total"), QStringList() << "21" << "15" << "100" << "25" << "80");
        QCOMPARE(rt->database()->scalar("SELECT SUM(Total) FROM Orders").toDouble(), 241.0);
        QCOMPARE(g->total(total).toDouble(), 241.0);
        QVERIFY(g->look(1, qty).style.bold);
        QVERIFY(!g->look(0, qty).style.bold);
        QVERIFY(!g->look(0, g->columnIndex("Customer")).style.background.isEmpty());
        QVERIFY(g->look(2, price).bar > 0.99);
        // sort by two columns
        g->sortBy("Region, Qty desc");
        QCOMPARE(columnText(g, "Customer"), QStringList() << "Ann" << "Cid" << "Bob" << "Dee" << "Eve");   // blanks last, like Excel
        g->sortBy("");
        QCOMPARE(columnText(g, "Customer").first(), QString("Ann"));
        // filters
        GridFilter f;
        QVERIFY(GridCondition::parse(">= 4", &f.condition));
        g->setColumnFilter("Qty", f);
        QCOMPARE(columnText(g, "Customer"), QStringList() << "Bob" << "Dee" << "Eve");
        QCOMPARE(g->total(qty).toDouble(), 19.0);
        GridFilter v;
        v.useValues = true;
        v.values << "South";
        v.blanks = true;
        g->setColumnFilter("Region", v);
        QCOMPARE(columnText(g, "Customer"), QStringList() << "Bob" << "Eve");
        int blanks = 0;
        QCOMPARE(g->distinctValues("Region", &blanks).size(), 2);   // under the Qty filter: South, West
        QCOMPARE(blanks, 1);
        g->clearFilters();
        QCOMPARE(g->model()->rowCount(), 5);
        const char *cond[][2] = { { "contains nn", "Ann" }, { "starts with C", "Cid" }, { "ends with b", "Bob" } };
        for (int i = 0; i < 3; ++i) { GridFilter x; QVERIFY2(GridCondition::parse(cond[i][0], &x.condition), cond[i][0]); g->setColumnFilter("Customer", x); QCOMPARE(columnText(g, "Customer"), QStringList() << cond[i][1]); }
        g->clearFilters();
        GridFilter top;
        QVERIFY(GridCondition::parse("top 2", &top.condition));
        g->setColumnFilter("Price", top);
        QCOMPARE(columnText(g, "Customer"), QStringList() << "Cid" << "Eve");
    }

    void gridEditsAndUndoes()
    {
        QVariantMap p;
        p["columnSettings"] = "Region | list=North, South, West, East\nQty | min=1 | max=50 | message=1 to 50 please\nCustomer | required | unique\nTotal | formula==[Qty] * [Price]";
        AppRuntime *rt = run(QList<WidgetItem>() << gridItem(p));
        DataGridView *g = qobject_cast<DataGridView *>(rt->widget("grid"));
        Database *db = rt->database();
        const int qty = g->columnIndex("Qty"), region = g->columnIndex("Region"), who = g->columnIndex("Customer"), total = g->columnIndex("Total");
        QSignalSpy edited(g, SIGNAL(cellEdited(int, QString, QVariant, QVariant)));
        QString err;
        QCOMPARE(g->setCells(QList<DataGridView::Edit>() << DataGridView::Edit{ 0, qty, "7" }, "x", true, &err), 1);
        QCOMPARE(edited.size(), 1);
        QCOMPARE(db->scalar("SELECT Qty FROM Orders WHERE _id = 1").toInt(), 7);
        QCOMPARE(g->cellValue(0, total).toDouble(), 73.5);
        // validation
        err.clear();
        QCOMPARE(g->setCells(QList<DataGridView::Edit>() << DataGridView::Edit{ 0, qty, "99" }, "x", true, &err), 0);
        QVERIFY2(err.contains("1 to 50 please"), qPrintable(err));
        err.clear();
        QCOMPARE(g->setCells(QList<DataGridView::Edit>() << DataGridView::Edit{ 0, who, "Bob" }, "x", true, &err), 0);
        QVERIFY(!err.isEmpty());
        QCOMPARE(g->setCells(QList<DataGridView::Edit>() << DataGridView::Edit{ 0, region, "Moon" }, "x", true, &err), 0);
        QCOMPARE(g->setCells(QList<DataGridView::Edit>() << DataGridView::Edit{ 0, total, "1" }, "x", true, &err), 0);
        QCOMPARE(g->choices(region), QStringList() << "North" << "South" << "West" << "East");
        QVERIFY(g->undo());
        QCOMPARE(db->scalar("SELECT Qty FROM Orders WHERE _id = 1").toInt(), 2);
        QCOMPARE(g->cellValue(0, total).toDouble(), 21.0);
        QVERIFY(g->redo());
        QCOMPARE(g->cellValue(0, total).toDouble(), 73.5);
        // rows
        QVariantMap m;
        m["Customer"] = "Fay";
        m["Qty"] = 3;
        m["Price"] = 2;
        const QVariant id = g->addRow(m, &err);
        QVERIFY(id.toInt() > 5);
        QCOMPARE(g->model()->rowCount(), 6);
        QCOMPARE(db->scalar("SELECT Total FROM Orders WHERE Customer = 'Fay'").toDouble(), 6.0);
        QCOMPARE(g->deleteRows(QList<int>() << 0 << 1), 2);
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Orders").toInt(), 4);
        g->undo();
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Orders").toInt(), 6);
        QCOMPARE(db->scalar("SELECT Customer FROM Orders WHERE _id = 1").toString(), QString("Ann"));
        g->undo();
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Orders").toInt(), 5);
        // copy, paste, fill
        g->setRangeSelected(0, g->horizontalHeader()->visualIndex(who) - (g->isColumnHidden(0) ? 1 : 0), 2, 1);
        QCOMPARE(g->copyText(), QString("Ann\nBob\n"));
        g->setRangeSelected(3, g->selectedRange().x() + 1, 1, 1);
        QCOMPARE(g->pasteText("South\t11\nEast\t12\n", &err), 4);
        QCOMPARE(QStringList(columnText(g, "Qty").mid(3)), QStringList() << "11" << "12");
        QCOMPARE(QStringList(columnText(g, "Region").mid(3)), QStringList() << "South" << "East");
        QCOMPARE(g->replaceAll("South", "West"), 2);
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Orders WHERE Region = 'West'").toInt(), 2);
        QVERIFY(g->find("cid"));
        QCOMPARE(g->currentIndex().row(), 2);
        // export what is shown
        const QString path = m_tmp.filePath("grid.xlsx");
        QVERIFY2(g->exportTo(path, &err), qPrintable(err));
        WorkbookData wb;
        QVERIFY(Xlsx::read(path, wb));
        QCOMPARE(wb.sheets.at(0).cell(3, 0).toString(), QString("Cid"));
        QVERIFY(g->exportTo(m_tmp.filePath("grid.csv"), &err));
    }

    void gridFromScripts()
    {
        const QString code =
            "var log = [];\n"
            "function grid_filtered(n) { log.push('filtered ' + n); }\n"
            "function grid_cellEdited(row, column, value, before) { log.push(row + column + value + '<' + before); }\n"
            "function grid_rowAdded(id) { log.push('added ' + id); }\n"
            "function MainForm_load() {\n"
            "grid.setColumn('Price', {format: '$0.00', total: 'max'});\n"
            "grid.highlight('Qty > 4 : green');\n"
            "grid.sortBy('Qty desc');\n"
            "out.text = [grid.cell(1, 'Customer'), grid.rowCount(), grid.total('Price'), grid.total('Qty', 'sum'), grid.column('Price').format].join('|');\n"
            "grid.setCell(1, 'Qty', 12);\n"
            "grid.addRow({Customer: 'Zed', Qty: 1});\n"
            "grid.filterColumn('Region', ['North']);\n"
            "var n1 = grid.rowCount();\n"
            "grid.filterColumn('Region');\n"
            "grid.filterColumn('Qty', '> 4');\n"
            "var n2 = grid.rowCount();\n"
            "grid.clearFilters();\n"
            "grid.undo();\n"
            "out2.text = [n1, n2, grid.rowCount()].join('|');\n"
            "}\n";
        AppRuntime *rt = run(QList<WidgetItem>() << gridItem() << item("Label", "out", QRect(0, 310, 200, 20)) << item("Label", "out2", QRect(0, 340, 200, 20)), code);
        bool ok = false;
        const QString out = rt->outputLog().join("\n") + rt->scripts()->evaluate("log.join('; ')", "javascript", &ok);
        QVERIFY2(qobject_cast<QLabel *>(rt->widget("out"))->text() == "Dee|5|100|22|$0.00", qPrintable(qobject_cast<QLabel *>(rt->widget("out"))->text() + "\n" + out));
        QCOMPARE(qobject_cast<QLabel *>(rt->widget("out2"))->text(), QString("2|2|5"));
        QVERIFY2(out.contains("1Qty12<10") && out.contains("added 6") && out.contains("filtered 2"), qPrintable(out));
    }

    void selectionStatistics()
    {
        AppRuntime *rt = run(QList<WidgetItem>() << item("Spreadsheet", "ss", QRect(0, 0, 1800, 300)));
        SpreadsheetWidget *ss = qobject_cast<SpreadsheetWidget *>(rt->widget("ss"));
        ss->addSheet("Plan", QVector<QVariantList>() << (QVariantList() << 2.0 << 5.0) << (QVariantList() << 3.0 << 7.0));
        ss->setCurrentSheet(ss->sheetNames().indexOf("Plan"));
        QWidget *top = ss->window();
        top->resize(1900, 400);   // wide: without installed fonts (Windows build machines) letters are wide boxes, and the text hides when it has no room
        top->show();
        QApplication::processEvents();
        QTableWidget *t = 0;
        foreach (QTableWidget *x, ss->findChildren<QTableWidget *>()) if (x->isVisible()) t = x;
        QVERIFY(t);
        t->setRangeSelected(QTableWidgetSelectionRange(0, 0, 1, 1), true);
        QApplication::processEvents();
        QLabel *stats = 0;
        foreach (QLabel *l, ss->findChildren<QLabel *>()) if (l->text().startsWith("Average")) stats = l;
        QVERIFY(stats);
        QCOMPARE(stats->text(), QString("Average: 4.25    Count: 4    Sum: 17"));
        QVERIFY(stats->isVisible());
    }

    void vbaFormulasAndLooks()
    {
        AppRuntime *rt = run(QList<WidgetItem>() << item("Spreadsheet", "ss", QRect(0, 0, 600, 300)) << item("Label", "out", QRect(0, 310, 200, 20)));
        SpreadsheetWidget *ss = qobject_cast<SpreadsheetWidget *>(rt->widget("ss"));
        ss->addSheet("Plan", QVector<QVariantList>() << (QVariantList() << 2.0 << 5.0) << (QVariantList() << 3.0 << 7.0));
        bool ok = false;
        const QString r = rt->scripts()->evaluate("Worksheets(\"Plan\").Range(\"C1:C2\").Formula = \"=A1*B1\"\nWorksheets(\"Plan\").Range(\"C3\").Value = \"=SUM(C1:C2)\"\n"
            "Worksheets(\"Plan\").Range(\"C3\").Font.Bold = True\nWorksheets(\"Plan\").Range(\"C3\").Interior.Color = RGB(255, 242, 179)\n"
            "Worksheets(\"Plan\").Range(\"C1:C3\").NumberFormat = \"$#,##0\"\nout.text = Worksheets(\"Plan\").Range(\"C2\").Formula & \" \" & Worksheets(\"Plan\").Range(\"C3\").Value", "vba", &ok);
        QVERIFY2(ok, qPrintable(r + rt->outputLog().join("\n")));
        QCOMPARE(qobject_cast<QLabel *>(rt->widget("out"))->text(), QString("=A2*B2 31"));
        QVERIFY(ss->cellStyle(0, 2, 2).bold);
        QCOMPARE(ss->cellStyle(0, 2, 2).background, QString("#fff2b3"));
        QCOMPARE(ss->cellStyle(0, 1, 2).format, QString("$#,##0"));
    }

    void rememberedLayout()
    {
        QVariantMap p;
        p["rememberLayout"] = true;
        AppRuntime *rt = run(QList<WidgetItem>() << gridItem(p));
        DataGridView *g = qobject_cast<DataGridView *>(rt->widget("grid"));
        GridColumn c = g->column("Price");
        c.format = "0.000";
        g->setColumn(c);
        g->sortBy("Price desc");
        QVERIFY(!rt->database()->tables().contains("_sgab_grid_layouts"));   // hidden from the app
        QTest::qWait(20);
        delete m_running.takeLast();
        // the same app again
        Project q = Project::createDefault();
        q.forms[0].widgets = QList<WidgetItem>() << gridItem(p);
        QStringList dbs = QDir(m_tmp.path()).entryList(QStringList() << "app*.db", QDir::Files, QDir::Time);
        int newest = 0;
        foreach (const QString &d, dbs) newest = qMax(newest, d.mid(3).section('.', 0, 0).toInt());
        q.database = m_tmp.filePath(QString("app%1.db").arg(newest));
        AppRuntime *again = new AppRuntime(q);
        m_running << again;
        again->setHeadless(true);
        QVERIFY(again->start());
        g = qobject_cast<DataGridView *>(again->widget("grid"));
        QCOMPARE(g->column("Price").format, QString("0.000"));
        QCOMPARE(columnText(g, "Customer").first(), QString("Cid"));
    }

    // ------------------------------------------------------------ Table Manager
    void tableStructure()
    {
        Database db;
        QVERIFY(db.open(m_tmp.filePath("structure.db")));
        db.exec("CREATE TABLE T (_id INTEGER PRIMARY KEY, Name TEXT, Age TEXT)");
        db.exec("CREATE INDEX T_name ON T (Name)");
        db.exec("INSERT INTO T (Name, Age) VALUES ('Ann', '31'), ('Bob', 'n/a')");
        QString err;
        QVERIFY2(TableTools::addColumn(db, "T", "City", "TEXT", &err), qPrintable(err));
        QVERIFY2(TableTools::renameColumn(db, "T", "Name", "Full_name", &err), qPrintable(err));
        QCOMPARE(db.scalar("SELECT Full_name FROM T WHERE _id = 2").toString(), QString("Bob"));
        QVERIFY2(TableTools::changeType(db, "T", "Age", "REAL", &err), qPrintable(err));
        QCOMPARE(db.scalar("SELECT typeof(Age) FROM T WHERE _id = 1").toString(), QString("real"));
        QVERIFY2(TableTools::removeColumn(db, "T", "City", &err), qPrintable(err));
        QCOMPARE(db.columnNames("T"), QStringList() << "Full_name" << "Age");
        QCOMPARE(db.scalar("SELECT COUNT(*) FROM sqlite_master WHERE type = 'index' AND tbl_name = 'T' AND name = 'T_name'").toInt(), 1);
        QVERIFY(TableTools::copyTable(db, "T", "T2", &err));
        QCOMPARE(db.scalar("SELECT COUNT(*) FROM T2").toInt(), 2);
        QVERIFY(!TableTools::copyTable(db, "T", "T2", &err));
    }

    void tableManagerShowsTables()
    {
        AppRuntime *rt = run(QList<WidgetItem>() << item("TableManager", "tm", QRect(0, 0, 760, 420)) << gridItem());
        TableManagerWidget *t = qobject_cast<TableManagerWidget *>(rt->widget("tm"));
        QVERIFY(t);
        QCOMPARE(t->tables(), QStringList() << "Orders");
        QCOMPARE(t->currentTable(), QString("Orders"));
        QCOMPARE(t->grid()->model()->rowCount(), 5);
        // a change made here shows in the other grid of the form
        QString err;
        DataGridView *other = qobject_cast<DataGridView *>(rt->widget("grid"));
        t->grid()->setCells(QList<DataGridView::Edit>() << DataGridView::Edit{ 0, t->grid()->columnIndex("Customer"), "Anna" }, "x", true, &err);
        QCOMPARE(columnText(other, "Customer").first(), QString("Anna"));
        QVERIFY(TableTools::createTable(*rt->database(), "Notes", QList<ColumnDef>(), &err) || !err.isEmpty());
        rt->database()->exec("CREATE TABLE Extra (_id INTEGER PRIMARY KEY, A TEXT)");
        t->refresh();
        QVERIFY(t->tables().contains("Extra"));
        t->setCurrentTable("Extra");
        QCOMPARE(t->grid()->model()->rowCount(), 0);
        QVERIFY(t->grid()->addRow(QVariantMap(), &err).toInt() > 0);
        QCOMPARE(rt->database()->scalar("SELECT COUNT(*) FROM Extra").toInt(), 1);
    }

    void bigTablesStayFast()
    {
        QVariantMap p;
        p["showTotals"] = true;
        p["conditionalFormats"] = "Qty : scale red yellow green\nPrice > 50 : green";
        AppRuntime *rt = run(QList<WidgetItem>() << gridItem(p));
        Database *db = rt->database();
        db->exec("WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 50000) INSERT INTO Orders (Customer, Region, Qty, Price) SELECT 'C' || i, 'North', i % 97, i % 101 FROM n");
        DataGridView *g = qobject_cast<DataGridView *>(rt->widget("grid"));
        QElapsedTimer t;
        t.start();
        rt->binder()->refreshAll();
        g->sortBy("Price desc, Qty");
        GridFilter f;
        GridCondition::parse("> 40", &f.condition);
        g->setColumnFilter("Qty", f);
        g->look(0, g->columnIndex("Qty"));
        QVERIFY(g->total(g->columnIndex("Qty"), "sum").toDouble() > 1000);
        QString err;
        g->setCells(QList<DataGridView::Edit>() << DataGridView::Edit{ 0, g->columnIndex("Customer"), "changed" }, "x", true, &err);
        QVERIFY2(t.elapsed() < 6000, qPrintable(QString::number(t.elapsed())));
    }
};

QTEST_MAIN(TestTables)
#include "test_tables.moc"
