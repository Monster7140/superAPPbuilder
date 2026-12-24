// Unit and integration tests for SuperGUIAppBuilder's core.
// Run headless with QT_QPA_PLATFORM=offscreen (set automatically by ctest).
#include <QtTest>
#include <QListWidget>
#include <QJSEngine>
#include <QAbstractButton>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QTableView>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QPushButton>
#include <functional>

#include "analyzer.h"
#include "chartwidget.h"
#include "csv.h"
#include "database.h"
#include "databinder.h"
#include "datagrid.h"
#include "gridcolumns.h"
#include "iconset.h"
#include "importer.h"
#include "modernwidgets.h"
#include "qrwidgets.h"
#include "payload.h"
#include "formcode.h"
#include "extrawidgets.h"
#include "sheetbuilder.h"
#include <QLCDNumber>
#include "project.h"
#include "pythonbridge.h"
#include "report.h"
#include "runtime.h"
#include "scripthost.h"
#include "transpiler.h"
#include "codeconverter.h"
#include "widgetfactory.h"
#include "widgetregistry.h"
#include "xlsx.h"
#include "zip.h"

static QString dataPath(const char *name) { return QStringLiteral(SGAB_TEST_DATA "/") + QLatin1String(name); }

static WidgetItem makeItem(const QString &type, const QString &name, const QRect &geo, const QVariantMap &props = QVariantMap())
{
    WidgetItem w;
    w.id = Project::newId();
    w.type = type;
    w.name = name;
    w.geometry = geo;
    w.props = props;
    return w;
}

class TestSgab : public QObject {
    Q_OBJECT
private:
    QTemporaryDir m_tmp;

    // Builds a headless runtime over a fresh database imported from tests/data/sales.xlsx.
    AppRuntime *makeRuntime(const QList<ScriptModule> &scripts, QList<WidgetItem> extra = QList<WidgetItem>())
    {
        static int n = 0;
        QString dbPath = m_tmp.filePath(QStringLiteral("rt%1.db").arg(++n));
        {
            Database db;
            db.open(dbPath);
            Importer::importFile(db, dataPath("sales.xlsx"));
        }
        Project p = Project::createDefault();
        p.scripts = scripts;
        p.database = dbPath;
        FormModel &f = p.forms[0];
        QVariantMap kpi;
        kpi["bindQuery"] = QStringLiteral("SELECT SUM(Amount) FROM Sales");
        QVariantMap grid;
        grid["bindTable"] = QStringLiteral("Sales");
        QVariantMap field;
        field["bindTable"] = QStringLiteral("Sales");
        field["bindColumn"] = QStringLiteral("Region");
        QVariantMap qty;
        qty["bindTable"] = QStringLiteral("Sales");
        qty["bindColumn"] = QStringLiteral("Quantity");
        qty["maximum"] = 100000;
        QVariantMap combo;
        combo["itemsTable"] = QStringLiteral("Sales");
        combo["itemsColumn"] = QStringLiteral("Product");
        QVariantMap search;
        search["targetGrid"] = QStringLiteral("grid1");
        f.widgets << makeItem("Label", "lblResult", QRect(10, 10, 200, 24))
                  << makeItem("LineEdit", "txtInput", QRect(10, 40, 200, 24))
                  << makeItem("Button", "btnCalc", QRect(10, 70, 100, 30))
                  << makeItem("KpiCard", "kpiTotal", QRect(220, 10, 180, 90), kpi)
                  << makeItem("DataGrid", "grid1", QRect(10, 110, 400, 200), grid)
                  << makeItem("LineEdit", "txtRegion", QRect(420, 110, 150, 24), field)
                  << makeItem("SpinBox", "spnQty", QRect(420, 140, 150, 24), qty)
                  << makeItem("ComboBox", "cboProduct", QRect(420, 170, 150, 24), combo)
                  << makeItem("SearchBox", "search1", QRect(420, 200, 150, 24), search)
                  << makeItem("Chart", "chart1", QRect(10, 320, 300, 200))
                  << makeItem("ListBox", "lstItems", QRect(320, 320, 150, 100))
                  << extra;
        AppRuntime *rt = new AppRuntime(p);
        rt->setHeadless(true);
        QString err;
        if (!rt->start(&err)) qWarning("runtime start failed: %s", qPrintable(err));
        return rt;
    }

    static QString lastOutput(AppRuntime *rt)
    {
        QStringList log = rt->outputLog();
        return log.isEmpty() ? QString() : log.last();
    }

private slots:
    void initTestCase() { QVERIFY(m_tmp.isValid()); }

    // ------------------------------------------------------------ zip / xlsx / csv
    void zipRoundTrip()
    {
        Zip::Writer w;
        QByteArray big(100000, 'x');
        w.add("a.txt", "hello");
        w.add("dir/b.bin", big);
        w.add(QStringLiteral("ünï.txt"), "utf8 name");
        Zip::Reader r;
        QVERIFY(r.setData(w.finish()));
        QCOMPARE(r.entries().size(), 3);
        QCOMPARE(r.read("a.txt"), QByteArray("hello"));
        QCOMPARE(r.read("dir/b.bin"), big);
        QCOMPARE(r.read(QStringLiteral("ünï.txt")), QByteArray("utf8 name"));
        QCOMPARE(Zip::crc32("123456789"), 0xCBF43926u);
    }

    void inflateRealExcelFile()
    {
        Zip::Reader r;
        QVERIFY(r.open(dataPath("sales.xlsx")));
        bool ok = false;
        QByteArray wb = r.read("xl/workbook.xml", &ok);
        QVERIFY(ok);
        QVERIFY(wb.contains("<sheet"));
    }

    void xlsxReadsOpenpyxlWorkbook()
    {
        WorkbookData wb;
        QString err;
        QVERIFY2(Xlsx::read(dataPath("mixed.xlsx"), wb, &err), qPrintable(err));
        QCOMPARE(wb.sheetNames(), QStringList() << "Mixed" << "Unicode Sheet" << "NoHeader");
        const SheetData *m = wb.sheet("Mixed");
        QVERIFY(m);
        QCOMPARE(m->cell(0, 0).toString(), QStringLiteral("Monthly KPI sheet"));
        QCOMPARE(m->cell(3, 0).toString(), QStringLiteral("Ann"));
        QCOMPARE(m->cell(3, 1).toDouble(), 10.0);
        QCOMPARE(m->cell(3, 3).toDate(), QDate(2023, 5, 1));
        QCOMPARE(m->cell(3, 4).toString(), QStringLiteral("02134"));
        QCOMPARE(m->cell(3, 5).toBool(), true);
        const SheetData *u = wb.sheet("unicode sheet");
        QVERIFY(u);
        QCOMPARE(u->cell(1, 0).toString(), QStringLiteral("Zürich"));
        QCOMPARE(u->cell(3, 0).toString(), QStringLiteral("東京"));
        QCOMPARE(u->cell(0, 2).toString(), QStringLiteral("Größe"));
    }

    void xlsxWriteReadRoundTrip()
    {
        WorkbookData wb;
        SheetData s;
        s.name = "Data [1]";   // invalid chars are sanitized
        s.rows << (QVariantList() << "Text" << "Number" << "Date" << "Bool" << "DateTime");
        s.rows << (QVariantList() << "a <&> \"b\"" << 3.25 << QDate(2024, 2, 29) << true << QDateTime(QDate(2024, 1, 2), QTime(13, 45, 10)));
        s.rows << (QVariantList() << QVariant() << -7 << QVariant() << false << QVariant());
        wb.sheets << s;
        SheetData s2;
        s2.name = "Second";
        s2.rows << (QVariantList() << "x");
        wb.sheets << s2;
        const QString path = m_tmp.filePath("rt.xlsx");
        QString err;
        QVERIFY2(Xlsx::write(path, wb, true, &err), qPrintable(err));
        WorkbookData back;
        QVERIFY(Xlsx::read(path, back, &err));
        QCOMPARE(back.sheets.size(), 2);
        QCOMPARE(back.sheets[0].name, QStringLiteral("Data _1_"));
        QCOMPARE(back.sheets[0].cell(1, 0).toString(), QStringLiteral("a <&> \"b\""));
        QCOMPARE(back.sheets[0].cell(1, 1).toDouble(), 3.25);
        QCOMPARE(back.sheets[0].cell(1, 2).toDate(), QDate(2024, 2, 29));
        QCOMPARE(back.sheets[0].cell(1, 3).toBool(), true);
        QCOMPARE(back.sheets[0].cell(1, 4).toDateTime(), QDateTime(QDate(2024, 1, 2), QTime(13, 45, 10)));
        QCOMPARE(back.sheets[0].cell(2, 1).toDouble(), -7.0);
        QVERIFY(!back.sheets[0].cell(2, 0).isValid());
    }

    void cellRefs()
    {
        QCOMPARE(Xlsx::columnName(0), QStringLiteral("A"));
        QCOMPARE(Xlsx::columnName(25), QStringLiteral("Z"));
        QCOMPARE(Xlsx::columnName(27), QStringLiteral("AB"));
        int r, c;
        QVERIFY(Xlsx::parseCellRef("AB12", r, c));
        QCOMPARE(r, 11);
        QCOMPARE(c, 27);
        QCOMPARE(Xlsx::fromSerial(45000).date(), QDate(2023, 3, 15));
    }

    void csvParsing()
    {
        SheetData s = Csv::parse(QString(QChar(0xFEFF)) + QStringLiteral("name;note;value\r\nA;\"x; y\";1\r\nB;\"he said \"\"hi\"\"\nnext line\";2\r\n"));
        QCOMPARE(s.rows.size(), 3);
        QCOMPARE(s.rows[1][1].toString(), QStringLiteral("x; y"));
        QCOMPARE(s.rows[2][1].toString(), QStringLiteral("he said \"hi\"\nnext line"));
        QCOMPARE(Csv::detectDelimiter("a\tb\tc"), QChar('\t'));
    }

    // ------------------------------------------------------------ importer
    void parseNumbers()
    {
        double d;
        QVERIFY(Importer::parseNumber("1,234.50", d)); QCOMPARE(d, 1234.5);
        QVERIFY(Importer::parseNumber("$99", d)); QCOMPARE(d, 99.0);
        QVERIFY(Importer::parseNumber("12%", d)); QCOMPARE(d, 0.12);
        QVERIFY(Importer::parseNumber("(250)", d)); QCOMPARE(d, -250.0);
        QVERIFY(Importer::parseNumber("-3.5e2", d)); QCOMPARE(d, -350.0);
        QVERIFY(!Importer::parseNumber("02134", d));
        QVERIFY(!Importer::parseNumber("1234567890123456789", d));
        QVERIFY(!Importer::parseNumber("12 apples", d));
        QVERIFY(!Importer::parseNumber("1,23", d));
    }

    void headerDetection()
    {
        WorkbookData wb;
        QVERIFY(Xlsx::read(dataPath("mixed.xlsx"), wb));
        QCOMPARE(Importer::detectHeaderRow(*wb.sheet("Mixed")), 2);
        QCOMPARE(Importer::detectHeaderRow(*wb.sheet("Unicode Sheet")), 0);
        QCOMPARE(Importer::detectHeaderRow(*wb.sheet("NoHeader")), -1);
        WorkbookData sales;
        QVERIFY(Xlsx::read(dataPath("sales.xlsx"), sales));
        QCOMPARE(Importer::detectHeaderRow(*sales.sheet("Sales")), 3);
    }

    void importDynamicSheet()
    {
        Database db;
        QVERIFY(db.open(":memory:"));
        QString err;
        QList<ImportResult> res = Importer::importFile(db, dataPath("mixed.xlsx"), QStringList(), QString(), true, &err);
        QCOMPARE(res.size(), 3);
        const ImportResult &m = res[0];
        QVERIFY2(m.ok(), qPrintable(m.error));
        QCOMPARE(m.table, QStringLiteral("Mixed"));
        QCOMPARE(m.rows, 4);
        QCOMPARE(m.columns, QStringList() << "Name" << "Score" << "Ratio" << "Joined" << "Zip" << "Flag" << "Amount_Text" << "Name_2");
        QCOMPARE(m.types, QStringList() << "TEXT" << "INTEGER" << "REAL" << "DATE" << "TEXT" << "INTEGER" << "REAL" << "TEXT");
        QCOMPARE(db.scalar("SELECT Amount_Text FROM Mixed WHERE Name='Ann'").toDouble(), 1234.5);
        QVERIFY(db.scalar("SELECT Amount_Text FROM Mixed WHERE Name='Cara'").isNull());
        QCOMPARE(db.scalar("SELECT Joined FROM Mixed WHERE Name='Bob'").toString(), QStringLiteral("2023-06-15"));
        QCOMPARE(db.scalar("SELECT Zip FROM Mixed WHERE Name='Ann'").toString(), QStringLiteral("02134"));
        QCOMPARE(db.scalar("SELECT COUNT(*) FROM Unicode_Sheet").toInt(), 3);
        QCOMPARE(db.scalar("SELECT Größe FROM Unicode_Sheet WHERE Ciudad='Zürich'").toDouble(), 87.88);
        QCOMPARE(res[2].headerRow, -1);
        QCOMPARE(db.columnNames("NoHeader"), QStringList() << "col_A" << "col_B" << "col_C");
        QCOMPARE(db.scalar("SELECT SUM(col_B) FROM NoHeader").toInt(), 55);
        QCOMPARE(db.sources().size(), 3);
    }

    void importAppendMode()
    {
        Database db;
        QVERIFY(db.open(":memory:"));
        Importer::importFile(db, dataPath("sales.xlsx"), QStringList() << "Customers");
        Importer::importFile(db, dataPath("sales.xlsx"), QStringList() << "Customers", QString(), false);
        QCOMPARE(db.rowCount("Customers"), qint64(14));
        Importer::importFile(db, dataPath("sales.xlsx"), QStringList() << "Customers");
        QCOMPARE(db.rowCount("Customers"), qint64(7));
    }

    void exportRoundTripAndSource()
    {
        Database db;
        QVERIFY(db.open(":memory:"));
        QList<ImportResult> res = Importer::importFile(db, dataPath("sales.xlsx"));
        QCOMPARE(res.size(), 4);
        QCOMPARE(db.rowCount("Sales"), qint64(60));
        db.exec("UPDATE Sales SET Quantity = 999 WHERE Order_ID = 1000");
        const QString out = m_tmp.filePath("export.xlsx");
        QString err;
        QVERIFY2(Importer::exportTables(db, QStringList() << "Sales" << "Customers", out, &err), qPrintable(err));
        WorkbookData wb;
        QVERIFY(Xlsx::read(out, wb));
        QCOMPARE(wb.sheetNames(), QStringList() << "Sales" << "Customers");
        QCOMPARE(wb.sheets[0].rows.size(), 61);
        QCOMPARE(wb.sheets[0].cell(0, 0).toString(), QStringLiteral("Order_ID"));
        QCOMPARE(wb.sheets[0].cell(1, 1).type(), QVariant::Date);
        QCOMPARE(wb.sheets[0].cell(1, 5).toInt(), 999);
        const QString src = m_tmp.filePath("source.xlsx");
        QVERIFY2(Importer::exportSource(db, dataPath("sales.xlsx"), src, &err), qPrintable(err));
        WorkbookData back;
        QVERIFY(Xlsx::read(src, back));
        QCOMPARE(back.sheetNames(), QStringList() << "Customers" << "Notes" << "Sales" << "Targets");
        // csv export
        const QString csv = m_tmp.filePath("t.csv");
        QVERIFY(Importer::exportTables(db, QStringList() << "Targets", csv, &err));
        SheetData cs;
        QVERIFY(Csv::read(csv, cs));
        QCOMPARE(cs.rows.size(), 5);
    }

    // ------------------------------------------------------------ analysis / report
    void analyzerFindsIssues()
    {
        Database db;
        QVERIFY(db.open(":memory:"));
        Importer::importFile(db, dataPath("sales.xlsx"));
        TableAnalysis a = Analyzer::analyze(db, "Sales");
        QCOMPARE(a.rows, qint64(60));
        bool outlier = false, casing = false, missing = false;
        foreach (const Recommendation &r, a.recommendations) {
            if (r.column == "Amount" && r.message.contains("outlier")) outlier = true;
            if (r.column == "Region" && r.message.contains("case/spaces")) casing = true;
            if (r.column == "Sales_Rep" && r.message.contains("missing")) missing = true;
        }
        QVERIFY(outlier);
        QVERIFY(casing);
        QVERIFY(missing);
        QVERIFY(!a.insights.isEmpty());
        QCOMPARE(Analyzer::pearson(QVector<double>() << 1 << 2 << 3, QVector<double>() << 2 << 4 << 6), 1.0);
        QueryResult g = Analyzer::groupBy(db, "Sales", "Category", "Amount");
        QVERIFY(g.ok());
        QCOMPARE(g.rows.size(), 3);
    }

    void reportBuilds()
    {
        Database db;
        QVERIFY(db.open(":memory:"));
        Importer::importFile(db, dataPath("sales.xlsx"));
        ReportBuilder rb(&db);
        rb.setTitle("Test report");
        rb.fullAnalysis();
        QVERIFY(rb.images().size() >= 2);
        QString html = rb.toHtml(true);
        QVERIFY(html.contains("Executive summary"));
        QVERIFY(html.contains("Recommendations"));
        QVERIFY(html.contains("data:image/png;base64,"));
        QVERIFY(rb.saveHtml(m_tmp.filePath("r.html")));
        QVERIFY(rb.savePdf(m_tmp.filePath("r.pdf")));
        QVERIFY(QFileInfo(m_tmp.filePath("r.pdf")).size() > 1000);
    }

    void chartRenders()
    {
        ChartWidget c;
        foreach (const QString &type, QStringList() << "bar" << "hbar" << "line" << "area" << "pie") {
            c.setChartType(type);
            c.setRows(QVariantList() << QVariant(QVariantList() << "A" << 3) << QVariant(QVariantList() << "B" << 7));
            QImage img = c.toImage(QSize(300, 200));
            QVERIFY(!img.isNull());
        }
    }

    // ------------------------------------------------------------ project / payload / registry
    void projectRoundTrip()
    {
        Project p = Project::createDefault();
        p.name = "Inventory";
        p.forms[0].widgets << makeItem("DataGrid", "grid1", QRect(1, 2, 300, 200));
        ScriptModule py;
        py.name = "Helpers";
        py.language = "python";
        py.code = "def f():\n    pass\n";
        p.scripts << py;
        const QString path = m_tmp.filePath("p.sgab");
        p.database = m_tmp.filePath("p.db");
        QVERIFY(p.save(path));
        QCOMPARE(p.database, QStringLiteral("p.db"));
        Project q;
        QVERIFY(Project::load(path, q));
        QCOMPARE(q.name, QStringLiteral("Inventory"));
        QCOMPARE(q.forms[0].widgets.size(), 1);
        QCOMPARE(q.forms[0].widgets[0].geometry, QRect(1, 2, 300, 200));
        QCOMPARE(q.scripts.size(), 2);
        QCOMPARE(q.databasePath(), m_tmp.filePath("p.db"));
        QCOMPARE(q.uniqueWidgetName("DataGrid"), QStringLiteral("grid2"));
    }

    void payloadAppend()
    {
        const QString player = m_tmp.filePath("player.bin");
        QFile f(player);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(5000, 'P'));
        f.close();
        const QString dbPath = m_tmp.filePath("payload.db");
        {
            Database db;
            db.open(dbPath);
            db.exec("CREATE TABLE t (x INTEGER)");
            db.exec("INSERT INTO t VALUES (42)");
        }
        Project p = Project::createDefault();
        p.name = "Exported";
        const QString exe = m_tmp.filePath("app.exe");
        QString err;
        QVERIFY2(Payload::appendToExecutable(player, exe, p, dbPath, &err), qPrintable(err));
        Payload::Content c;
        QVERIFY(Payload::readFromExecutable(exe, c, &err));
        QCOMPARE(c.project.name, QStringLiteral("Exported"));
        QVERIFY(c.database.size() > 0);
        // re-export from an exported app strips the old payload
        const QString exe2 = m_tmp.filePath("app2.exe");
        QVERIFY(Payload::appendToExecutable(exe, exe2, p, QString(), &err));
        QVERIFY(QFileInfo(exe2).size() < QFileInfo(exe).size());
        QVERIFY(Payload::readFromExecutable(exe2, c, &err));
        QVERIFY(!Payload::readFromExecutable(player, c, &err));
    }

    void everyWidgetTypeCreates()
    {
        QWidget parent;
        foreach (const WidgetType &t, WidgetRegistry::instance().types()) {
            WidgetItem item = makeItem(t.id, "w_" + t.id, QRect(QPoint(0, 0), t.defaultSize), t.defaults());
            QWidget *w = WidgetFactory::create(item, &parent, true);
            QVERIFY2(w, qPrintable(t.id));
            QCOMPARE(WidgetFactory::typeOf(w), t.id);
            QVERIFY(!WidgetRegistry::icon(t).isNull());
        }
        QCOMPARE(WidgetRegistry::instance().types().size(), 64);   // 43 classic + 18 modern + 3 sign-in
    }

    // ------------------------------------------------------------ binding
    void dataBindingSynchronizes()
    {
        AppRuntime *rt = makeRuntime(QList<ScriptModule>());
        DataBinder *b = rt->binder();
        QLineEdit *region = qobject_cast<QLineEdit *>(rt->widget("txtRegion"));
        QSpinBox *qty = qobject_cast<QSpinBox *>(rt->widget("spnQty"));
        QTableView *grid = qobject_cast<QTableView *>(rt->widget("grid1"));
        QVERIFY(region && qty && grid);
        QCOMPARE(grid->model()->rowCount(), 60);
        QCOMPARE(b->currentRow("Sales"), 0);
        QCOMPARE(region->text(), b->currentRecord("Sales").value("Region").toString());
        b->setCurrentRow("Sales", 5);
        QCOMPARE(grid->currentIndex().row(), 5);
        QCOMPARE(qty->value(), b->currentRecord("Sales").value("Quantity").toInt());
        // edit through the widget -> database
        qty->setValue(777);
        QMetaObject::invokeMethod(qty, "editingFinished");
        int id = b->currentRecord("Sales").value("_id").toInt();
        QCOMPARE(rt->database()->scalar("SELECT Quantity FROM Sales WHERE _id = ?", QVariantList() << id).toInt(), 777);
        // KPI follows database changes made elsewhere
        KpiCard *kpi = qobject_cast<KpiCard *>(rt->widget("kpiTotal"));
        rt->database()->exec("UPDATE Sales SET Amount = 1");
        QCOMPARE(kpi->valueText(), QStringLiteral("60"));
        // combo items from distinct values
        QComboBox *cbo = qobject_cast<QComboBox *>(rt->widget("cboProduct"));
        QVERIFY(cbo->count() >= 5);
        // search box filters the grid
        QLineEdit *search = qobject_cast<QLineEdit *>(rt->widget("search1"));
        search->setText("Laptop");
        QVERIFY(grid->model()->rowCount() > 0);
        QVERIFY(grid->model()->rowCount() < 60);
        search->clear();
        QCOMPARE(grid->model()->rowCount(), 60);
        // add + delete records
        int before = b->rowCount("Sales");
        b->addRecord("Sales");
        QCOMPARE(b->rowCount("Sales"), before + 1);
        QVERIFY(b->deleteCurrent("Sales"));
        QCOMPARE(b->rowCount("Sales"), before);
        delete rt;
    }

    // ------------------------------------------------------------ scripting
    void javascriptControlsWidgets()
    {
        ScriptModule m;
        m.code =
            "var clicks = 0;\n"
            "function MainForm_load() { print('loaded ' + db.tables().length); }\n"
            "function btnCalc_clicked() {\n"
            "  clicks++;\n"
            "  var total = db.scalar('SELECT SUM(Quantity) FROM Sales WHERE Region = ?', ['North']);\n"
            "  lblResult.text = 'North qty: ' + total;\n"
            "  var rows = db.query('SELECT Category, COUNT(*) AS n FROM Sales GROUP BY Category ORDER BY Category');\n"
            "  lstItems.setItems(rows.map(function (r) { return r.Category + '=' + r.n; }));\n"
            "  chart1.setData(rows.map(function (r) { return [r.Category, r.n]; }));\n"
            "  txtInput.text = rows.Sum('n');\n"
            "}\n"
            "function txtInput_changed(v) { app.setStatus('changed ' + v); }\n";
        AppRuntime *rt = makeRuntime(QList<ScriptModule>() << m);
        QVERIFY(rt->outputLog().join("\n").contains("loaded 4"));
        QVERIFY(rt->scripts()->dispatch("btnCalc", "clicked"));
        QLabel *lbl = qobject_cast<QLabel *>(rt->widget("lblResult"));
        int north = rt->database()->scalar("SELECT SUM(Quantity) FROM Sales WHERE Region = 'North'").toInt();
        QCOMPARE(lbl->text(), QStringLiteral("North qty: %1").arg(north));
        QCOMPARE(qobject_cast<QLineEdit *>(rt->widget("txtInput"))->text(), QStringLiteral("60"));
        QCOMPARE(WidgetAdapter::items(rt->widget("lstItems")).size(), 3);
        QCOMPARE(qobject_cast<ChartWidget *>(rt->widget("chart1"))->labels().size(), 3);
        // VB-style handler names map to the same event
        QVERIFY(rt->scripts()->hasHandler("btnCalc", "click"));
        bool ok = false;
        QCOMPARE(rt->scripts()->evaluate("clicks", "javascript", &ok), QStringLiteral("1"));
        QVERIFY(ok);
        // errors carry module + line
        QString e = rt->scripts()->evaluate("undefinedFunction()", "javascript", &ok);
        QVERIFY(!ok);
        QVERIFY(e.contains("ReferenceError"));
        delete rt;
    }

    // The output of tests/data/r/behaviour.R is compared with the output of the real R program (behaviour.txt, R 4.3).
    void rMatchesTheRProgram()
    {
        QFile code(QStringLiteral(SGAB_TEST_DATA "/r/behaviour.R")), expected(QStringLiteral(SGAB_TEST_DATA "/r/behaviour.txt"));
        QVERIFY(code.open(QIODevice::ReadOnly) && expected.open(QIODevice::ReadOnly));
        Project p;
        ScriptModule m;
        m.name = "Behaviour";
        m.language = "r";
        m.code = QString::fromUtf8(code.readAll());
        p.scripts << m;
        AppRuntime rt(p);
        rt.setHeadless(true);
        QString err;
        QVERIFY2(rt.start(&err, m_tmp.filePath("r.db")), qPrintable(err));
        const QStringList want = QString::fromUtf8(expected.readAll()).remove('\r').trimmed().split('\n');
        const QStringList got = rt.outputLog().join("\n").trimmed().split('\n');
        for (int i = 0; i < qMin(want.size(), got.size()); ++i)
            QVERIFY2(got.at(i).trimmed().endsWith(want.at(i).trimmed()), qPrintable(QString("line %1: expected '%2', got '%3'").arg(i + 1).arg(want.at(i), got.at(i))));
        QCOMPARE(got.size(), want.size());
    }
    // every function that the editor offers and the translator accepts exists
    void rFunctionsExist()
    {
        QJSEngine e;
        QVERIFY(!e.evaluate(Transpiler::prelude()).isError());
        const QStringList all = Transpiler::rFunctionList();
        QVERIFY(all.size() > 200);
        // written directly by the translator
        const QStringList inlined = QStringList() << "stop" << "invisible" << "library" << "require" << "function" << "switch" << "tryCatch" << "try" << "return" << "missing";
        QStringList missing;
        foreach (const QString &f, all) {
            const QString name = f.left(f.indexOf('('));
            if (inlined.contains(name)) continue;
            const Transpiler::Result t = Transpiler::toJavaScript("f <- " + name + "\n", "r", QStringList());
            if (!t.ok()) { missing << name + ": " + t.errors.join(" "); continue; }
            const QJSValue v = e.evaluate("(function () { " + t.js + "\nreturn typeof f; })()");
            if (v.toString() != "function") missing << name + ": " + v.toString() + " " + t.js;
        }
        QVERIFY2(missing.isEmpty(), qPrintable(missing.join("\n")));
    }
    // Vectors and data frames keep their meaning when R code is converted.
    void rVectorsConvert_data()
    {
        QTest::addColumn<QString>("language");
        foreach (const QString &l, Project::languages()) QTest::newRow(qPrintable(l)) << l;
    }
    void rVectorsConvert()
    {
        QFETCH(QString, language);
        if (language == "python" && !PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        const QString code = QString::fromUtf8(
            "btnGo_clicked <- function() {\n"
            "    sales <- data.frame(region = c(\"N\", \"S\", \"N\", \"E\"), amount = c(10, 20, 30, 5), stringsAsFactors = FALSE)\n"
            "    big <- sales[sales$amount > 8, ]\n"
            "    sales$double <- sales$amount * 2\n"
            "    totals <- tapply(sales$amount, sales$region, sum)\n"
            "    q <- quantile(sales$amount)\n"
            "    best <- names(sort(totals, decreasing = TRUE))[1]\n"
            "    few <- subset(sales, amount < 15 & region != \"E\")\n"
            "    perRegion <- aggregate(amount ~ region, data = sales, FUN = mean)\n"
            "    squares <- c()\n"
            "    for (i in 1:3) squares[i] <- i^2\n"
            "    day <- as.Date(\"2026-01-31\") + 1\n"
            "    lblResult$text <- paste(nrow(big), sum(sales$double), totals[[\"N\"]], q[[\"75%\"]], best, nrow(few), perRegion$amount[2], centre(sales$amount),\n"
            "                            paste(rev(squares), collapse = \"-\"), format(day, \"%d/%m\"), round(2.5), max(sapply(sales$region, nchar)), sep = \"|\")\n"
            "}\n"
            "centre <- function(x) sum((x - mean(x))^2)\n");
        const QStringList names = QStringList() << "lblResult" << "btnGo";
        const CodeConverter::Result r = CodeConverter::convert(code, "r", language, names, "Vectors");
        QVERIFY2(language == "r" || (r.ok && !r.code.contains("TODO")), qPrintable(r.error + r.code));
        Project p;
        FormModel f;
        f.name = "Main";
        f.widgets << makeItem("Label", "lblResult", QRect(0, 0, 400, 20)) << makeItem("Button", "btnGo", QRect(0, 30, 100, 30));
        p.forms << f;
        ScriptModule m;
        m.name = "Vectors";
        m.language = language;
        m.code = language == "r" ? code : r.code;
        p.scripts << m;
        AppRuntime rt(p);
        rt.setHeadless(true);
        QTemporaryDir tmp;
        QString err;
        QVERIFY2(rt.start(&err, tmp.filePath("x.db")), qPrintable(err));
        QVERIFY2(rt.scripts()->dispatch("btnGo", "clicked"), qPrintable(rt.outputLog().join("\n") + m.code));
        QVERIFY(rt.scripts()->waitForPython(20000));
        const QString text = WidgetAdapter::text(rt.widget("lblResult"));
        QVERIFY2(text == QLatin1String("3|130|40|22.5|N|1|20|368.75|9-4-1|01/02|2|1"), qPrintable(text + "\n" + rt.outputLog().join("\n") + "\n" + m.code));
    }
    void rErrorsNameTheLine()
    {
        const Transpiler::Result bad = Transpiler::toJavaScript("x <- 1\ny <- c(1, 2\nz <- 3\n", "r", QStringList());
        QVERIFY(!bad.ok());
        QVERIFY2(bad.errors.first().contains(QRegExp("Line [23]:")), qPrintable(bad.errors.first()));
        const Transpiler::Result lib = Transpiler::toJavaScript("library(ggplot2)\n", "r", QStringList());
        QVERIFY(lib.ok());
        QVERIFY(lib.warnings.join(" ").contains("ggplot2"));
        // at the top level the value of a line is printed, but not the result of a call of the app
        const QString js = Transpiler::toJavaScript("x <- 2\nx\napp$refresh()\nf <- function() invisible(x)\nf()\n", "r", QStringList()).js;
        QCOMPARE(js.count("print("), 1);
    }

    void vbaErrorHandling()
    {
        const QString vba = QString::fromUtf8(
            "Function Safe(n)\n"
            "    On Error GoTo Failed\n"
            "    If n = 0 Then Err.Raise vbObjectError + 5, \"Safe\", \"zero\"\n"
            "    Safe = \"ok\" & n\n"
            "    Exit Function\n"
            "Failed:\n"
            "    Safe = \"failed: \" & Err.Description\n"
            "End Function\n"
            "Function Skips()\n"
            "    Dim t\n"
            "    t = \"a\"\n"
            "    On Error Resume Next\n"
            "    Err.Raise 5, , \"first\"\n"
            "    If Err.Number <> 0 Then t = t & Err.Number\n"
            "    Err.Clear\n"
            "    t = t & \"b\" & Err.Number\n"
            "    On Error GoTo 0\n"
            "    Skips = t\n"
            "End Function\n"
            "Function Grade(n)\n"
            "    Select Case n\n"
            "        Case 1, 2: Grade = \"low\"\n"
            "        Case 3 To 5: Grade = \"mid\"\n"
            "        Case Is > 5: Grade = \"high\"\n"
            "        Case Else: Grade = \"none\"\n"
            "    End Select\n"
            "    If Not n = 1 Then Grade = Grade & \"!\"\n"
            "End Function\n");
        const QString calls = "\n;[Safe(0), Safe(4), Skips(), Grade(1), Grade(4), Grade(9), Grade(0)].join('|')";
        const QString want = "failed: zero|ok4|a5b0|low|mid!|high!|none!";
        const Transpiler::Result t = Transpiler::toJavaScript(vba, "vba", QStringList());
        QVERIFY2(t.ok(), qPrintable(t.errors.join("\n")));
        QJSEngine e;
        e.evaluate(Transpiler::prelude());
        QCOMPARE(e.evaluate(t.js + calls).toString(), want);
        // Select Case keeps its meaning in every language
        foreach (const QString &to, QStringList() << "javascript" << "csharp" << "java" << "cpp" << "r") {
            const QString grade = vba.mid(vba.indexOf("Function Grade"));
            const CodeConverter::Result r = CodeConverter::convert(grade, "vba", to);
            QVERIFY2(r.ok && !r.code.contains("TODO"), qPrintable(r.error + r.code));
            const QString js = to == "javascript" ? r.code : Transpiler::toJavaScript(r.code, to, QStringList()).js;
            const QString name = js.contains("function Grade") ? "Grade" : "grade";
            QJSEngine e2;
            e2.evaluate(Transpiler::prelude());
            QCOMPARE(e2.evaluate(js + QString("\n;[%1(1), %1(4), %1(9), %1(0)].join('|')").arg(name)).toString(), QStringLiteral("low|mid!|high!|none!"));
        }
    }
    void javaTextAndRows()
    {
        const Transpiler::Result t = Transpiler::toJavaScript(
            "String clean(String s) { return s.replace(\"-\", \"+\"); }\n"
            "String product() { Map<String, Object> row = grid1.selectedRow(); return row.get(\"Product\") + \"/\" + row.containsKey(\"None\"); }\n", "java", QStringList() << "grid1");
        QVERIFY2(t.ok(), qPrintable(t.errors.join("\n")));
        QJSEngine e;
        e.evaluate(Transpiler::prelude());
        e.evaluate("var grid1 = { selectedRow: function () { return { Product: 'Lamp' }; } };");
        QCOMPARE(e.evaluate(t.js + "\n;clean('a-b-c') + '|' + product()").toString(), QStringLiteral("a+b+c|Lamp/false"));
    }

    void vbaModuleRuns()
    {
        ScriptModule m;
        m.language = "vba";
        m.name = "VbaModule";
        m.code =
            "Option Explicit\n"
            "' Totals per region using VBA syntax\n"
            "Dim counter As Integer\n"
            "\n"
            "Function Grade(ByVal score As Double) As String\n"
            "    If score >= 90 Then\n"
            "        Grade = \"A\"\n"
            "    ElseIf score >= 75 Then\n"
            "        Grade = \"B\"\n"
            "    Else\n"
            "        Grade = \"C\"\n"
            "    End If\n"
            "End Function\n"
            "\n"
            "Sub btnCalc_Click()\n"
            "    Dim rows, r, total As Double, i As Integer, s As String\n"
            "    Dim arr(3) As Integer\n"
            "    Set rows = db.Query(\"SELECT Region, SUM(Amount) AS amt FROM Sales GROUP BY Region ORDER BY Region\")\n"
            "    For Each r In rows\n"
            "        total = total + r(\"amt\")\n"
            "    Next r\n"
            "    For i = 0 To 3\n"
            "        arr(i) = i * 2\n"
            "    Next i\n"
            "    counter = counter + 1\n"
            "    s = \"Total: \" & Format(total, \"0.00\") & \" grade \" & Grade(80) & \" arr=\" & arr(3)\n"
            "    lblResult.Text = s\n"
            "    Select Case counter\n"
            "        Case 1, 2\n"
            "            Debug.Print \"first\"; counter\n"
            "        Case 3 To 5\n"
            "            Debug.Print \"middle\"\n"
            "        Case Else\n"
            "            Debug.Print \"late\"\n"
            "    End Select\n"
            "    Dim n As Long\n"
            "    n = 0\n"
            "    Do While n < 5\n"
            "        n = n + 1\n"
            "    Loop\n"
            "    If n = 5 And Not (n <> 5) Then MsgBox \"Done \" & n, vbInformation\n"
            "    With txtInput\n"
            "        .Text = UCase(\"vba\") & Len(\"abcd\") & Mid(\"Hello\", 2, 3)\n"
            "    End With\n"
            "End Sub\n";
        AppRuntime *rt = makeRuntime(QList<ScriptModule>() << m);
        QString translated = rt->scripts()->translatedSource("VbaModule");
        QCOMPARE(translated.count('\n'), m.code.count('\n'));
        QVERIFY2(rt->scripts()->dispatch("btnCalc", "clicked"), qPrintable(translated));
        QString log = rt->outputLog().join("\n");
        QVERIFY2(!log.contains("ERROR"), qPrintable(log + "\n" + translated));
        double total = rt->database()->scalar("SELECT SUM(Amount) FROM Sales").toDouble();
        QLabel *lbl = qobject_cast<QLabel *>(rt->widget("lblResult"));
        QCOMPARE(lbl->text(), QStringLiteral("Total: %1 grade B arr=6").arg(QString::number(total, 'f', 2)));
        QVERIFY(log.contains("first 1"));
        QVERIFY(log.contains("[message] Done 5"));
        QCOMPARE(qobject_cast<QLineEdit *>(rt->widget("txtInput"))->text(), QStringLiteral("VBA4ell"));
        delete rt;
    }

    void csharpModuleRuns()
    {
        ScriptModule m;
        m.language = "csharp";
        m.name = "CsModule";
        m.code =
            "using System;\n"
            "using System.Collections.Generic;\n"
            "\n"
            "public class SalesForm\n"
            "{\n"
            "    private int clicks = 0;\n"
            "\n"
            "    private double Total(string region)\n"
            "    {\n"
            "        return (double)db.Scalar(\"SELECT SUM(Quantity) FROM Sales WHERE Region = ?\", new List<object> { region });\n"
            "    }\n"
            "\n"
            "    public void btnCalc_Click(object sender, EventArgs e)\n"
            "    {\n"
            "        clicks++;\n"
            "        var totals = new Dictionary<string, double>();\n"
            "        List<string> regions = new List<string>();\n"
            "        foreach (var row in db.Query(\"SELECT DISTINCT Region FROM Sales WHERE Region IN ('North','South') ORDER BY Region\"))\n"
            "        {\n"
            "            string r = row[\"Region\"];\n"
            "            regions.Add(r);\n"
            "            totals[r] = Total(r);\n"
            "        }\n"
            "        int[] nums = { 1, 2, 3 };\n"
            "        int sum = 0;\n"
            "        for (int i = 0; i < nums.Length; i++) sum += nums[i];\n"
            "        string msg = $\"Regions: {regions.Count}, sum={sum}, clicks={clicks}\";\n"
            "        lblResult.Text = msg;\n"
            "        Console.WriteLine(\"North={0:N0} Rounded={1}\", totals[\"North\"], Math.Round(2.567, 2));\n"
            "        try { throw new Exception(\"boom\"); } catch (Exception ex) { Console.WriteLine(\"caught \" + ex.message); }\n"
            "        if (string.IsNullOrEmpty(txtInput.Text)) txtInput.Text = String.Join(\"|\", regions);\n"
            "    }\n"
            "}\n";
        AppRuntime *rt = makeRuntime(QList<ScriptModule>() << m);
        QString translated = rt->scripts()->translatedSource("CsModule");
        QVERIFY2(rt->scripts()->dispatch("btnCalc", "clicked"), qPrintable(translated));
        QString log = rt->outputLog().join("\n");
        QVERIFY2(!log.contains("ERROR"), qPrintable(log + "\n" + translated));
        QCOMPARE(qobject_cast<QLabel *>(rt->widget("lblResult"))->text(), QStringLiteral("Regions: 2, sum=6, clicks=1"));
        int north = rt->database()->scalar("SELECT SUM(Quantity) FROM Sales WHERE Region = 'North'").toInt();
        QVERIFY2(log.contains(QStringLiteral("North=%1 Rounded=2.57").arg(QLocale(QLocale::English).toString(north))), qPrintable(log));
        QVERIFY(log.contains("caught boom"));
        QCOMPARE(qobject_cast<QLineEdit *>(rt->widget("txtInput"))->text(), QStringLiteral("North|South"));
        delete rt;
    }

    void javaModuleRuns()
    {
        ScriptModule m;
        m.language = "java";
        m.name = "JavaModule";
        m.code =
            "import java.util.*;\n"
            "\n"
            "public class App {\n"
            "    static int counter = 0;\n"
            "\n"
            "    public static void btnCalc_clicked() {\n"
            "        List<String> names = new ArrayList<>();\n"
            "        Map<String, Integer> counts = new HashMap<>();\n"
            "        for (Object o : db.query(\"SELECT Category FROM Sales\")) {\n"
            "            String c = ((Map) o).get(\"Category\").toString();\n"
            "            if (!counts.containsKey(c)) { counts.put(c, 0); names.add(c); }\n"
            "            counts.put(c, counts.get(c) + 1);\n"
            "        }\n"
            "        Collections.sort(names);\n"
            "        int total = 0;\n"
            "        for (String n : names) total += counts.get(n);\n"
            "        counter++;\n"
            "        System.out.println(String.format(\"%d categories, %d rows, %.1f avg\", names.size(), total, (double) total / names.size()));\n"
            "        lblResult.setText(\"Java total \" + total);\n"
            "        StringBuilder unused = null;\n"
            "    }\n"
            "}\n";
        AppRuntime *rt = makeRuntime(QList<ScriptModule>() << m);
        QString translated = rt->scripts()->translatedSource("JavaModule");
        rt->scripts()->dispatch("btnCalc", "clicked");
        QString log = rt->outputLog().join("\n");
        QVERIFY2(!log.contains("ERROR"), qPrintable(log + "\n" + translated));
        QVERIFY2(log.contains("3 categories, 60 rows, 20.0 avg"), qPrintable(log + "\n" + translated));
        QCOMPARE(qobject_cast<QLabel *>(rt->widget("lblResult"))->text(), QStringLiteral("Java total 60"));
        delete rt;
    }

    void cppModuleRuns()
    {
        ScriptModule m;
        m.language = "cpp";
        m.name = "CppModule";
        m.code =
            "#include <iostream>\n"
            "#include <vector>\n"
            "#include <map>\n"
            "using namespace std;\n"
            "\n"
            "double average(const vector<double>& v) {\n"
            "    double s = 0;\n"
            "    for (auto x : v) s += x;\n"
            "    return v.empty() ? 0 : s / v.size();\n"
            "}\n"
            "\n"
            "void btnCalc_clicked() {\n"
            "    vector<double> prices;\n"
            "    map<string, int> seen;\n"
            "    for (auto row : db.query(\"SELECT Product, Unit_Price FROM Sales\")) {\n"
            "        string p = row[\"Product\"];\n"
            "        if (seen.count(p) == 0) { seen[p] = 1; prices.push_back(row[\"Unit_Price\"]); }\n"
            "    }\n"
            "    int n = static_cast<int>(prices.size());\n"
            "    cout << \"Products: \" << n << endl;\n"
            "    std::string label = \"Avg price \" + std::to_string(average(prices) > 100 ? 1 : 0);\n"
            "    lblResult->setText(label);\n"
            "    printf(\"%d items\\n\", n);\n"
            "}\n";
        AppRuntime *rt = makeRuntime(QList<ScriptModule>() << m);
        QString translated = rt->scripts()->translatedSource("CppModule");
        rt->scripts()->dispatch("btnCalc", "clicked");
        QString log = rt->outputLog().join("\n");
        QVERIFY2(!log.contains("ERROR"), qPrintable(log + "\n" + translated));
        int products = rt->database()->scalar("SELECT COUNT(DISTINCT Product) FROM Sales").toInt();
        QVERIFY2(log.contains(QStringLiteral("Products: %1").arg(products)), qPrintable(log + "\n" + translated));
        QVERIFY(log.contains(QStringLiteral("%1 items").arg(products)));
        QCOMPARE(qobject_cast<QLabel *>(rt->widget("lblResult"))->text(), QStringLiteral("Avg price 1"));
        delete rt;
    }

    void pythonModuleRuns()
    {
        if (!PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        ScriptModule m;
        m.language = "python";
        m.name = "PyModule";
        m.code =
            "import statistics\n"
            "\n"
            "def btnCalc_clicked():\n"
            "    rows = db.query('SELECT Amount FROM Sales')\n"
            "    amounts = [r['Amount'] for r in rows]\n"
            "    lblResult.text = 'median %.2f' % statistics.median(amounts)\n"
            "    lstItems.setItems(db.tables())\n"
            "    print('python saw', len(amounts), 'rows')\n"
            "    db.exec(\"UPDATE Sales SET Sales_Rep = 'Py' WHERE Sales_Rep IS NULL\")\n"
            "\n"
            "def txtInput_changed(value):\n"
            "    app.setStatus('typed ' + value)\n"
            "\n"
            "def broken_handler():\n"
            "    raise ValueError('expected failure')\n";
        AppRuntime *rt = makeRuntime(QList<ScriptModule>() << m);
        QVERIFY(rt->scripts()->dispatch("btnCalc", "clicked"));
        QVERIFY(rt->scripts()->waitForPython(20000));
        QString log = rt->outputLog().join("\n");
        QVERIFY2(log.contains("python saw 60 rows"), qPrintable(log));
        QVERIFY(qobject_cast<QLabel *>(rt->widget("lblResult"))->text().startsWith("median "));
        QCOMPARE(WidgetAdapter::items(rt->widget("lstItems")).size(), 4);
        QCOMPARE(rt->database()->scalar("SELECT COUNT(*) FROM Sales WHERE Sales_Rep IS NULL").toInt(), 0);
        QVERIFY(rt->scripts()->callFunction("broken_handler"));
        rt->scripts()->waitForPython(10000);
        QVERIFY(rt->outputLog().join("\n").contains("ValueError: expected failure"));
        delete rt;
    }

    void excelAndReportApiFromScript()
    {
        ScriptModule m;
        m.code =
            "function run(out, src) {\n"
            "  var names = excel.sheets(src);\n"
            "  var data = excel.read(src, 'Targets');\n"
            "  var objs = excel.readObjects(src, 'Sales');\n"
            "  excel.write(out, [['Region','Total']].concat(db.rows('SELECT Region, SUM(Amount) FROM Sales GROUP BY Region')), 'Summary');\n"
            "  var imported = excel.importFile(out, {prefix: 'x_'});\n"
            "  report.clear(); report.title('Script report');\n"
            "  report.kpi('Rows', db.count('Sales'));\n"
            "  report.table('SELECT Region, COUNT(*) AS n FROM Sales GROUP BY Region', 'By region');\n"
            "  report.chart('SELECT Region, SUM(Amount) FROM Sales GROUP BY Region', 'pie', 'Share');\n"
            "  report.analysis('Customers');\n"
            "  report.show();\n"
            "  var recs = analysis.recommendations('Sales');\n"
            "  var stats = analysis.describe('Sales');\n"
            "  return [names.length, data.length, objs.length, imported.join(','), recs.length > 0, stats.rows].join(';');\n"
            "}\n";
        AppRuntime *rt = makeRuntime(QList<ScriptModule>() << m);
        QString out = m_tmp.filePath("script_out.xlsx");
        bool ok = false;
        QString r = rt->scripts()->evaluate(QStringLiteral("run('%1', '%2')").arg(out, dataPath("sales.xlsx")), "javascript", &ok);
        QVERIFY2(ok, qPrintable(r));
        QCOMPARE(r, QStringLiteral("4;5;60;x_Summary;true;60"));
        QVERIFY(rt->database()->hasTable("x_Summary"));
        QVERIFY(rt->lastReportHtml().contains("Script report"));
        QVERIFY(rt->lastReportHtml().contains("By region"));
        delete rt;
    }

    // Rows written, charted and reported from scripts keep the columns of the query and the sheets of the code.
    void scriptRowsKeepColumnOrder_data()
    {
        QTest::addColumn<QString>("language");
        QTest::newRow("javascript") << "javascript";
        QTest::newRow("python") << "python";
    }

    void scriptRowsKeepColumnOrder()
    {
        QFETCH(QString, language);
        QScopedPointer<AppRuntime> rt(makeRuntime(QList<ScriptModule>()));
        const QString dir = m_tmp.filePath(QStringLiteral("order_") + language);
        QDir().mkpath(dir);
        const QString code = QStringLiteral(
            "excel.writeSheets('%1/a.xlsx', [['Zeta', db.table('SELECT Region, COUNT(*) AS Orders, SUM(Amount) AS Amount FROM Sales GROUP BY Region')],"   // Qt before 5.12 sorts the keys of {...} literals
            " ['Alpha', db.query('SELECT Region, Quantity, Amount FROM Sales LIMIT 2')]])\n"
            "chart1.setData(db.query('SELECT Product, SUM(Amount) AS Amount FROM Sales GROUP BY Product'))\n"
            "excel.exportQuery('SELECT Region, Amount FROM Sales LIMIT 2', '%1/q.csv')\n"
            "report.table(db.query('SELECT Region, Amount FROM Sales LIMIT 2'), 'x')\n").arg(dir);
        bool ok = false;
        rt->scripts()->evaluate(code, language, &ok);
        QVERIFY2(ok, qPrintable(rt->outputLog().join('\n')));
        rt->scripts()->waitForPython();
        WorkbookData wb;
        QVERIFY(Importer::readAny(dir + "/a.xlsx", wb));
        QCOMPARE(wb.sheetNames(), QStringList() << "Zeta" << "Alpha");
        QCOMPARE(wb.sheets.at(0).cell(0, 0).toString(), QStringLiteral("Region"));
        QCOMPARE(wb.sheets.at(0).cell(0, 1).toString(), QStringLiteral("Orders"));
        QVERIFY(wb.sheets.at(0).cell(1, 2).toDouble() > 0);
        QCOMPARE(wb.sheets.at(1).cell(0, 1).toString(), QStringLiteral("Quantity"));
        QCOMPARE(wb.sheets.at(1).rows.size(), 3);
        ChartWidget *c = qobject_cast<ChartWidget *>(rt->widget("chart1"));
        QVERIFY(c->labels().contains(rt->database()->scalar("SELECT Product FROM Sales LIMIT 1").toString()));
        QFile csv(dir + "/q.csv");
        QVERIFY(csv.open(QIODevice::ReadOnly));
        QVERIFY(csv.readAll().contains("Region,Amount"));   // a real CSV file, not a renamed workbook
        const QString html = rt->report().toHtml(true);
        QVERIFY(html.indexOf("<th>Region") >= 0 && html.indexOf("<th>Region") < html.indexOf("<th>Amount"));
    }

    void codeKeepsWhatTheUserEntered()
    {
        QScopedPointer<AppRuntime> rt(makeRuntime(QList<ScriptModule>()));
        auto run = [&](const QString &js) { bool ok = false; QString r = rt->scripts()->evaluate(js, "javascript", &ok); return ok ? r : "ERROR " + r; };
        // styling a box from code (a validation message) keeps the text typed into it
        qobject_cast<QLineEdit *>(rt->widget("txtInput"))->setText("typed by the user");
        run("txtInput.set('background', '#FFE0E0'); txtInput.enabled = false; txtInput.set('fontSize', 14);");
        QCOMPARE(run("txtInput.text"), QStringLiteral("typed by the user"));
        QVERIFY(!rt->widget("txtInput")->isEnabled());
        qobject_cast<QComboBox *>(rt->widget("cboProduct"))->setCurrentIndex(2);
        const QString picked = run("cboProduct.value");
        run("cboProduct.set('toolTip', 'x')");
        QCOMPARE(run("cboProduct.value"), picked);
        // properties set by code are used by later refreshes
        run("kpiTotal.set('prefix', 'EUR '); chart1.title = 'Mine'; chart1.set('bindQuery', 'SELECT Region, SUM(Amount) FROM Sales GROUP BY 1'); chart1.title = 'Mine';"
            "db.exec('UPDATE Sales SET Quantity = Quantity')");
        QVERIFY(run("kpiTotal.text").startsWith("EUR "));
        QCOMPARE(run("chart1.title"), QStringLiteral("Mine"));
        // widgets without a text ignore it (this used to recurse until the app crashed)
        foreach (const WidgetType &t, WidgetRegistry::instance().types())
            QVERIFY2(!run(QStringLiteral("var w = app.createWidget('%1', 't%1', 0, 0); w.text = 'x'; w.value = 'x'; w.title = 'x'; w.remove(); 'ok'").arg(t.id)).startsWith("ERROR"), qPrintable(t.id));
        run("app.createWidget('Label', 'lblNew', 0, 0)");
        QCOMPARE(run("app.widgets().indexOf('lblNew') >= 0"), QStringLiteral("true"));
    }

    void untouchedFieldsAreNotWritten()
    {
        QScopedPointer<AppRuntime> rt(makeRuntime(QList<ScriptModule>()));
        Database *db = rt->database();
        db->exec("UPDATE Sales SET Quantity = NULL WHERE _id = 1");
        QSpinBox *q = qobject_cast<QSpinBox *>(rt->widget("spnQty"));
        QMetaObject::invokeMethod(q, "editingFinished");   // tabbing through the field
        QVERIFY(db->scalar("SELECT Quantity FROM Sales WHERE _id = 1").isNull());
        q->setValue(7);
        QMetaObject::invokeMethod(q, "editingFinished");
        QCOMPARE(db->scalar("SELECT Quantity FROM Sales WHERE _id = 1").toInt(), 7);
        // a record without a date shows a blank date field, not the date of the record before it
        QVariantMap p;
        p["bindTable"] = "Sales";
        p["bindColumn"] = "Date";
        QString err;
        QVERIFY(rt->createWidget("DateEdit", "dtDate", QRect(0, 0, 120, 26), p, QString(), &err));
        db->exec("UPDATE Sales SET Date = NULL WHERE _id = 2");
        bool ok = false;
        QVERIFY(!rt->scripts()->evaluate("dtDate.value", "javascript", &ok).isEmpty());
        rt->binder()->setCurrentRow("Sales", 1);
        QCOMPARE(rt->scripts()->evaluate("dtDate.value", "javascript", &ok), QString());
        QMetaObject::invokeMethod(rt->widget("dtDate"), "editingFinished");
        QVERIFY(db->scalar("SELECT Date FROM Sales WHERE _id = 2").isNull());
    }

    void transactionsRefreshOnceAndRollBack()
    {
        ScriptModule m;
        m.name = "M";
        m.language = "javascript";
        m.code = "function btnCalc_clicked() { db.begin(); db.exec('DELETE FROM Sales'); throw new Error('stop'); }";
        QScopedPointer<AppRuntime> rt(makeRuntime(QList<ScriptModule>() << m));
        Database *db = rt->database();
        const int n = db->scalar("SELECT COUNT(*) FROM Sales").toInt();
        QSignalSpy spy(db, SIGNAL(dataChanged(QString)));
        bool ok = false;
        rt->scripts()->evaluate("db.begin(); for (var i = 0; i < 50; i++) db.insert('Sales', {Region: 'New'}); db.commit();", "javascript", &ok);
        QVERIFY(ok);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Sales").toInt(), n + 50);
        // a handler that fails half way changes nothing and leaves no transaction open
        qobject_cast<QPushButton *>(rt->widget("btnCalc"))->click();
        QVERIFY(!db->inTransaction());
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Sales").toInt(), n + 50);
    }

    void handlerKeys()
    {
        QCOMPARE(Transpiler::handlerKey("btnSave_Click"), QStringLiteral("btnsave_clicked"));
        QCOMPARE(Transpiler::handlerKey("cboRegion_SelectedIndexChanged"), QStringLiteral("cboregion_changed"));
        QCOMPARE(Transpiler::handlerKey("Timer1_Tick"), QStringLiteral("timer1_timeout"));
        QCOMPARE(Transpiler::handlerKey("MainForm_Load"), QStringLiteral("mainform_load"));
        QCOMPARE(Transpiler::handlerKey("my_grid_selected"), QStringLiteral("my_grid_selected"));
    }

    void preludeHelpers()
    {
        AppRuntime *rt = makeRuntime(QList<ScriptModule>());
        struct C { const char *expr; const char *expected; };
        const C cases[] = {
            {"Format(1234.5, '#,##0.00')", "1,234.50"},
            {"Format(0.256, '0.0%')", "25.6%"},
            {"Format(CDate('2024-03-05'), 'dd/mm/yyyy')", "05/03/2024"},
            {"__format('{0:N2}|{1,5}|{2:P0}', 1234.567, 'ab', 0.5)", "1,234.57|   ab|50%"},
            {"__printf('%05d|%-4s|%.3f|%,d', 42, 'x', 3.14159, 1234567)", "00042|x   |3.142|1,234,567"},
            {"InStr('Hello', 'l') + ',' + Mid('Hello', 2) + ',' + Right('Hello', 3)", "3,ello,llo"},
            {"DateDiff('d', '2024-01-01', '2024-03-01')", "60"},
            {"CInt(2.5) + CInt(3.5)", "6"},
            {"(1234567.891).toLocaleString() + '|' + (-42).toLocaleString() + '|' + (130818).toLocaleString()", "1,234,567.891|-42|130,818"},
            {"[3,1,2].OrderBy().join(',') + [1,2,3].Sum()", "1,2,36"},
            {"(function(){ var d = new Dictionary(); d.Add('a', 1); d.Item('b', 2); return d.Count + ':' + d.Keys().join(''); })()", "2:ab"},
            {"(function(){ var m = new __Map(); m.put('x', 5); return m.get('x') + m.length; })()", "6"},
            {"'abc'.Substring(1, 1) + 'a,b'.Split(',').length + 'x'.PadLeft(3, '0')", "b200x"},
            {"int.Parse('1,200') + double.Parse('0.5')", "1200.5"},
        };
        for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            bool ok = false;
            QString r = rt->scripts()->evaluate(QLatin1String(cases[i].expr), "javascript", &ok);
            QVERIFY2(ok, qPrintable(QString::fromLatin1(cases[i].expr) + " -> " + r));
            QCOMPARE(r, QString::fromUtf8(cases[i].expected));
        }
        delete rt;
    }

    void builtinActionsHeadless()
    {
        QVariantMap imp;
        imp["filePath"] = dataPath("mixed.xlsx");
        imp["sheets"] = QStringLiteral("Mixed");
        imp["tablePrefix"] = QStringLiteral("imp_");
        QVariantMap rep;
        rep["reportTables"] = QStringLiteral("Customers");
        ScriptModule m;
        m.code = "var importedTables = '';\nfunction btnImp_imported(t) { importedTables = t.join(','); }\n";
        AppRuntime *rt = makeRuntime(QList<ScriptModule>() << m,
                                     QList<WidgetItem>() << makeItem("ExcelImport", "btnImp", QRect(0, 0, 100, 30), imp)
                                                         << makeItem("ReportButton", "btnRep", QRect(0, 0, 100, 30), rep));
        qobject_cast<QAbstractButton *>(rt->widget("btnImp"))->click();
        QVERIFY(rt->database()->hasTable("imp_Mixed"));
        bool ok;
        QCOMPARE(rt->scripts()->evaluate("importedTables", "javascript", &ok), QStringLiteral("imp_Mixed"));
        qobject_cast<QAbstractButton *>(rt->widget("btnRep"))->click();
        QVERIFY(rt->lastReportHtml().contains("Table: Customers"));
        delete rt;
    }

    // The shipped example: every handler of every language must run without errors.
    void exampleProjectRuns()
    {
        Project p;
        QString err;
        QVERIFY2(Project::load(QStringLiteral(SGAB_TEST_DATA "/../../examples/sales_manager.sgab"), p, &err), qPrintable(err));
        runExampleChecks(p);
    }

    // Converting the example's code to another language: every module is converted, then the
    // whole app runs with exactly the same checks as the original.
    void exampleRunsAfterConverting_data()
    {
        QTest::addColumn<QString>("language");
        foreach (const QString &l, Project::languages()) QTest::newRow(qPrintable(l)) << l;
    }
    void exampleRunsAfterConverting()
    {
        QFETCH(QString, language);
        if (language == QLatin1String("python") && !PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        Project p;
        QString err;
        QVERIFY2(Project::load(QStringLiteral(SGAB_TEST_DATA "/../../examples/sales_manager.sgab"), p, &err), qPrintable(err));
        QStringList report;
        for (int i = 0; i < p.scripts.size(); ++i) {
            ScriptModule &m = p.scripts[i];
            // TopProducts uses Python-only features (lambda, comprehensions, tuple unpacking):
            // checked separately in pythonOnlyCodeIsKept()
            if (m.name == QLatin1String("TopProducts") || m.language == language) continue;
            CodeConverter::Result r = CodeConverter::convert(m.code, m.language, language, p.widgetNames(), m.name);
            QVERIFY2(r.ok, qPrintable(m.name + ": " + r.error));
            QVERIFY2(!r.code.contains("TODO"), qPrintable(m.name + " -> " + language + "\n" + r.code + "\n" + r.warnings.join("\n")));
            report << m.name + " (" + m.language + " -> " + language + ")";
            m.code = r.code;
            m.language = language;
            // and back again: the round trip must still be valid code of the original language
        }
        runExampleChecks(p);
        if (QTest::currentTestFailed()) {
            foreach (const ScriptModule &m, p.scripts) qDebug().noquote() << "=====" << m.name << m.language << "\n" << m.code;
        }
    }

    // Every ordered pair of languages: each module of the example travels through all 30
    // conversions (JavaScript -> Python -> VBA -> ... -> JavaScript, an Euler circuit over the
    // seven languages), every intermediate result must be valid code of its language, and the
    // app must still behave exactly like the original at the end.
    void conversionChainCoversEveryPair()
    {
        if (!PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        const QStringList langs = Project::languages();
        // Hierholzer on the complete directed graph of the languages
        QMap<int, QList<int> > out;
        for (int a = 0; a < langs.size(); ++a)
            for (int b = langs.size() - 1; b >= 0; --b) if (a != b) out[a] << b;
        QList<int> stack, circuit;
        stack << langs.indexOf("javascript");
        while (!stack.isEmpty()) {
            int v = stack.last();
            if (!out[v].isEmpty()) stack << out[v].takeLast();
            else circuit.prepend(stack.takeLast());
        }
        QCOMPARE(circuit.size(), langs.size() * (langs.size() - 1) + 1);
        Project p;
        QString err;
        QVERIFY2(Project::load(QStringLiteral(SGAB_TEST_DATA "/../../examples/sales_manager.sgab"), p, &err), qPrintable(err));
        int conversions = 0;
        for (int i = 0; i < p.scripts.size(); ++i) {
            ScriptModule &m = p.scripts[i];
            if (m.name == QLatin1String("TopProducts")) continue;
            // start from the module's own language: rotate the circuit there
            QString code = m.code, lang = m.language;
            if (lang != QLatin1String("javascript")) {
                CodeConverter::Result r = CodeConverter::convert(code, lang, "javascript", p.widgetNames(), m.name);
                QVERIFY2(r.ok && !r.code.contains("TODO"), qPrintable(m.name + ": " + r.error + r.code));
                code = r.code;
                lang = "javascript";
            }
            for (int k = 1; k < circuit.size(); ++k) {
                const QString to = langs.at(circuit.at(k));
                CodeConverter::Result r = CodeConverter::convert(code, lang, to, p.widgetNames(), m.name);
                QVERIFY2(r.ok, qPrintable(QString("%1: %2 -> %3: %4\n%5").arg(m.name, lang, to, r.error, code)));
                QVERIFY2(!r.code.contains("TODO"), qPrintable(QString("%1: %2 -> %3\n%4").arg(m.name, lang, to, r.code)));
                if (to != QLatin1String("javascript") && to != QLatin1String("python")) {
                    Transpiler::Result t = Transpiler::toJavaScript(r.code, to, p.widgetNames());
                    QVERIFY2(t.ok(), qPrintable(QString("%1 in %2 does not translate: %3\n%4").arg(m.name, to, t.errors.join("; "), r.code)));
                }
                code = r.code;
                lang = to;
                ++conversions;
            }
            m.code = code;
            m.language = lang;
        }
        QCOMPARE(conversions, 8 * 42);   // 8 convertible modules x 42 language pairs
        runExampleChecks(p);
    }

    // Code with no equivalent in the target is kept, as TODO comments with the original text.
    void pythonOnlyCodeIsKept()
    {
        Project p;
        QString err;
        QVERIFY2(Project::load(QStringLiteral(SGAB_TEST_DATA "/../../examples/sales_manager.sgab"), p, &err), qPrintable(err));
        const ScriptModule *top = 0;
        foreach (const ScriptModule &m, p.scripts) if (m.name == QLatin1String("TopProducts")) top = &m;
        QVERIFY(top);
        foreach (const QString &to, QStringList() << "javascript" << "vba" << "csharp" << "java" << "cpp" << "r") {
            CodeConverter::Result r = CodeConverter::convert(top->code, "python", to, p.widgetNames(), top->name);
            QVERIFY2(r.ok, qPrintable(r.error));
            QVERIFY(!r.warnings.isEmpty());
            QVERIFY2(r.code.contains("TODO convert by hand"), qPrintable(r.code));
            QVERIFY(r.code.contains("sorted(totals.items(), key=lambda kv: kv[1], reverse=True)[:5]"));   // original kept
            QVERIFY(r.code.contains("btnTopProducts_clicked"));                                             // handler kept
            QVERIFY2(r.code.contains(to == "vba" ? "console1.append \"Top 5 products by revenue (computed in Python):\"" : to == "r" ? "console1$append(\"Top 5 products by revenue (computed in Python):\")" : "console1.append(\"Top 5 products by revenue (computed in Python):\")"), qPrintable(r.code));
            if (to != "javascript") QVERIFY(Transpiler::toJavaScript(r.code, to, p.widgetNames()).ok());
        }
        // broken source: an error, no result
        CodeConverter::Result bad = CodeConverter::convert("function f( {", "javascript", "python");
        QVERIFY(!bad.ok);
        QVERIFY(!bad.error.isEmpty());
    }

    // A VBA Function that returns early (name = value: Exit Function) converts to a plain return.
    void vbaFunctionResultConverts()
    {
        const QString vba = QStringLiteral(
            "Function grade(score)\n"
            "    If score >= 90 Then\n"
            "        grade = \"A\"\n"
            "        Exit Function\n"
            "    End If\n"
            "    grade = \"B\"\n"
            "End Function\n"
            "Function total(a, b)\n"
            "    total = a\n"
            "    total = total + b\n"
            "End Function\n");
        foreach (const QString &to, QStringList() << "javascript" << "python" << "csharp" << "java" << "cpp" << "r") {
            CodeConverter::Result r = CodeConverter::convert(vba, "vba", to);
            QVERIFY2(r.ok, qPrintable(r.error));
            QVERIFY2(!r.code.contains("__r_"), qPrintable(r.code));
            QString js = r.code;
            if (to == "python") continue;
            if (to != "javascript") {
                Transpiler::Result t = Transpiler::toJavaScript(r.code, to, QStringList());
                QVERIFY2(t.ok(), qPrintable(t.errors.join("; ") + "\n" + r.code));
                js = t.js;
            }
            QJSEngine e;
            if (to == "r") e.evaluate(Transpiler::prelude());
            QJSValue v = e.evaluate(js + "\n;[grade(95), grade(10), total(2, 3)].join(',')");
            QVERIFY2(!v.isError(), qPrintable(v.toString() + "\n" + js));
            QCOMPARE(v.toString(), QStringLiteral("A,B,5"));
        }
        // Math.max / Math.min survive every language
        const QString js = QStringLiteral("function clampStars(x) {\n    return Math.max(1, Math.min(5, x));\n}\n");
        foreach (const QString &to, QStringList() << "vba" << "csharp" << "java" << "cpp" << "r") {
            CodeConverter::Result r = CodeConverter::convert(js, "javascript", to);
            QVERIFY2(r.ok && !r.code.contains("TODO"), qPrintable(r.error + r.code));
            Transpiler::Result t = Transpiler::toJavaScript(r.code, to, QStringList());
            QVERIFY2(t.ok(), qPrintable(t.errors.join("; ") + "\n" + r.code));
            QJSEngine e;
            e.evaluate(Transpiler::prelude());
            QJSValue v = e.evaluate(t.js + "\n;[clampStars(9), clampStars(-2), clampStars(3)].join(',')");
            QVERIFY2(!v.isError() && v.toString() == QStringLiteral("5,1,3"), qPrintable(to + ": " + v.toString() + "\n" + r.code + "\n" + t.js));
        }
    }

    // Common constructs in every direction, checked by running the converted code.
    void convertedConstructsRun_data()
    {
        QTest::addColumn<QString>("language");
        foreach (const QString &l, Project::languages()) QTest::newRow(qPrintable(l)) << l;
    }
    void convertedConstructsRun()
    {
        QFETCH(QString, language);
        if (language == QLatin1String("python") && !PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        const QString js =
            "// constructs\n"
            "function btnGo_clicked() {\n"
            "    var total = 0, names = [];\n"
            "    for (var i = 1; i <= 5; i++) total += i;            // 15\n"
            "    for (var k = 10; k > 0; k -= 3) total = total + 1;  // 4 more\n"
            "    var rows = db.query(\"SELECT Region FROM Sales GROUP BY Region ORDER BY Region\");\n"
            "    for (var j = 0; j < rows.length; j++) {\n"
            "        if (rows[j].Region == \"North\") continue;\n"
            "        names.push(rows[j].Region);\n"
            "    }\n"
            "    var n = 0;\n"
            "    while (n < 3) { n++; }\n"
            "    var label = total > 10 ? \"big\" : \"small\";\n"
            "    if (!(n == 3) || label == \"x\") { label = \"wrong\"; } else if (names.length > 0 && names.indexOf(\"West\") >= 0) { label = label + \"!\"; }\n"
            "    switch (n) { case 1: label = \"one\"; break; case 3: label += \"3\"; break; default: label = \"other\"; }\n"
            "    var t = \"\";\n"
            "    try { t = \"ok\"; } catch (e) { t = \"err\"; }\n"
            "    lblResult.text = total + \"|\" + names.join(\",\") + \"|\" + label + \"|\" + square(4) + \"|\" + t;\n"
            "}\n"
            "function square(x) {\n"
            "    return x * x;\n"
            "}\n";
        CodeConverter::Result r = CodeConverter::convert(js, "javascript", language, QStringList() << "lblResult" << "btnGo", "Constructs");
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY2(!r.code.contains("TODO"), qPrintable(r.code));
        Project p;
        FormModel f;
        f.name = "Main";
        f.widgets << makeItem("Label", "lblResult", QRect(0, 0, 400, 20)) << makeItem("Button", "btnGo", QRect(0, 30, 100, 30));
        p.forms << f;
        ScriptModule m;
        m.name = "Constructs";
        m.language = language;
        m.code = r.code;
        p.scripts << m;
        AppRuntime rt(p);
        rt.setHeadless(true);
        QTemporaryDir tmp;
        QVERIFY(QFile::copy(QStringLiteral(SGAB_TEST_DATA "/../../examples/sales_manager.db"), tmp.filePath("x.db")));
        QString err;
        QVERIFY2(rt.start(&err, tmp.filePath("x.db")), qPrintable(err));
        QVERIFY(rt.scripts()->dispatch("btnGo", "clicked"));
        QVERIFY(rt.scripts()->waitForPython(20000));
        QCOMPARE(WidgetAdapter::text(rt.widget("lblResult")), QStringLiteral("19|East,South,West,east ,south |big!3|16|ok"));
    }

    // Module variables, dictionaries, error handling, continue, do/while and text functions:
    // JavaScript -> A -> B for every pair of languages, and the program of B is run.
    void harderConstructsEveryPair_data()
    {
        QTest::addColumn<QString>("first");
        QTest::addColumn<QString>("second");
        foreach (const QString &a, Project::languages())
            foreach (const QString &b, Project::languages()) QTest::newRow(qPrintable(a + "-" + b)) << a << b;
    }
    void harderConstructsEveryPair()
    {
        QFETCH(QString, first);
        QFETCH(QString, second);
        if ((first == "python" || second == "python") && !PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        const QString js =
            "// a counter used by two functions\n"
            "var count = 2;\n"
            "var log = [];\n"
            "\n"
            "function btnGo_clicked() {\n"
            "    var out = [], seen = {}, words = ['red', 'blue', 'red', '', 'green'];\n"
            "    for (var i = 0; i < words.length; i++) {\n"
            "        if (words[i] === '') continue;\n"
            "        var w = words[i];\n"
            "        if (seen[w]) { seen[w] = seen[w] + 1; } else { seen[w] = 1; }\n"
            "        out.push(w.toUpperCase().substring(0, 3));\n"
            "    }\n"
            "    do { count++; } while (count < 5);\n"
            "    remember('go');\n"
            "    remember('stop');\n"
            "    var info = { name: 'Ann', tags: ['x', 'y'] };\n"
            "    info.name = info.name + '!';\n"
            "    lblResult.text = out.join('-') + '|' + seen['red'] + '|' + count + '|' + log.join('/') + '|' + info.name + info.tags.length + '|' +\n"
            "        safe(0) + '|' + safe(4) + '|' + kind('b') + kind('z') + '|' + twice(2.5).toFixed(2) + '|' + 'a-b-c'.replace(/-/g, '+') + '|' + pick([3, 8, 5]);\n"
            "}\n"
            "\n"
            "function remember(text) {\n"
            "    log.push(text + count);\n"
            "    count += 1;\n"
            "}\n"
            "\n"
            "function safe(n) {\n"
            "    var state = 'ok';\n"
            "    try {\n"
            "        if (n == 0) throw new Error('zero');\n"
            "        state = 'n' + n;\n"
            "    } catch (e) {\n"
            "        return 'failed: ' + e.message;\n"
            "    }\n"
            "    return state;\n"
            "}\n"
            "\n"
            "function kind(k) {\n"
            "    var text;\n"
            "    switch (k) {\n"
            "    case 'a': case 'b': text = 'first'; break;\n"
            "    case 'c': text = 'second'; break;\n"
            "    default: text = 'other';\n"
            "    }\n"
            "    return text;\n"
            "}\n"
            "\n"
            "function twice(x) { return x * 2; }\n"
            "\n"
            "function pick(list) {\n"
            "    var best = list[0];\n"
            "    for (var i = 1; i < list.length; i++) if (list[i] > best) best = list[i];\n"
            "    for (var k = list.length - 1; k >= 0; k--) { if (list[k] == best) return 'max ' + best + ' at ' + k; }\n"
            "    return '';\n"
            "}\n";
        const QStringList names = QStringList() << "lblResult" << "btnGo";
        CodeConverter::Result a = CodeConverter::convert(js, "javascript", first, names, "Harder");
        QVERIFY2((a.ok || first == "javascript") && !a.code.contains("TODO"), qPrintable(a.error + a.code));
        const QString codeA = first == "javascript" ? js : a.code;
        CodeConverter::Result b = CodeConverter::convert(codeA, first, second, names, "Harder");
        QVERIFY2((b.ok || first == second) && !b.code.contains("TODO"), qPrintable(b.error + b.code));
        const QString codeB = first == second ? codeA : b.code;
        Project p;
        FormModel f;
        f.name = "Main";
        f.widgets << makeItem("Label", "lblResult", QRect(0, 0, 400, 20)) << makeItem("Button", "btnGo", QRect(0, 30, 100, 30));
        p.forms << f;
        ScriptModule m;
        m.name = "Harder";
        m.language = second;
        m.code = codeB;
        p.scripts << m;
        AppRuntime rt(p);
        rt.setHeadless(true);
        QTemporaryDir tmp;
        QString err;
        QVERIFY2(rt.start(&err, tmp.filePath("x.db")), qPrintable(err));
        QVERIFY2(rt.scripts()->dispatch("btnGo", "clicked"), qPrintable(rt.outputLog().join("\n") + codeB));
        QVERIFY(rt.scripts()->waitForPython(20000));
        const QString expected = QStringLiteral("RED-BLU-RED-GRE|2|7|go5/stop6|Ann!2|failed: zero|n4|firstother|5.00|a+b+c|max 8 at 1");
        QVERIFY2(WidgetAdapter::text(rt.widget("lblResult")) == expected, qPrintable(WidgetAdapter::text(rt.widget("lblResult")) + "\n" + rt.outputLog().join("\n") + "\n---- " + first + "\n" + codeA + "\n---- " + second + "\n" + codeB));
    }

    // The modern widgets driven from every language: events in, properties out.
    void modernWidgetsEveryLanguage_data()
    {
        QTest::addColumn<QString>("language");
        foreach (const QString &l, Project::languages()) QTest::newRow(qPrintable(l)) << l;
    }
    void modernWidgetsEveryLanguage()
    {
        QFETCH(QString, language);
        if (language == QLatin1String("python") && !PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        const QString js =
            "function Main_load() {\n"
            "    list1.set('bindQuery', \"SELECT Sales_Rep, COUNT(*) || ' orders', ROUND(SUM(Amount)) FROM Sales WHERE Sales_Rep <> '' GROUP BY 1 ORDER BY 3 DESC\");\n"
            "}\n"
            "function list1_selected(title, index, row) {\n"
            "    av1.text = title;\n"
            "    av1.subtitle = 'Sales rep';\n"
            "    rate1.value = 4.5;\n"
            "    ring1.value = 72;\n"
            "    badge1.text = 'Top ' + (index + 1);\n"
            "    badge1.variant = 'success';\n"
            "    steps1.current = 2;\n"
            "    tl1.items = ['Picked|now|' + title];\n"
            "}\n"
            "function tags1_changed(value) {\n"
            "    lblResult.text = 'tags:' + value + ':' + tags1.selected;\n"
            "}\n"
            "function tab1_changed(text, index) {\n"
            "    lblResult.text = 'tab:' + text + ':' + index + ':' + tab1.current;\n"
            "}\n"
            "function bar1_action(text) {\n"
            "    lblResult.text = 'action:' + text;\n"
            "}\n";
        QStringList names = QStringList() << "lblResult" << "list1" << "av1" << "rate1" << "ring1" << "badge1" << "steps1" << "tags1" << "tab1" << "bar1" << "tl1";
        CodeConverter::Result r = CodeConverter::convert(js, "javascript", language, names, "Modern");
        QVERIFY2(r.ok && !r.code.contains("TODO"), qPrintable(r.error + r.code));
        Project p;
        FormModel f;
        f.name = "Main";
        QVariantMap tags;
        tags["items"] = QStringList() << "Furniture" << "Electronics" << "Office";
        tags["selectable"] = QStringLiteral("multi");
        QVariantMap tabs;
        tabs["items"] = QStringList() << "All" << "North" << "South";
        f.widgets << makeItem("Label", "lblResult", QRect(0, 0, 400, 20)) << makeItem("CardList", "list1", QRect(0, 30, 300, 300))
                  << makeItem("Avatar", "av1", QRect(310, 30, 200, 48)) << makeItem("Rating", "rate1", QRect(310, 90, 150, 28))
                  << makeItem("ProgressRing", "ring1", QRect(310, 130, 120, 120)) << makeItem("Badge", "badge1", QRect(310, 260, 100, 24))
                  << makeItem("Steps", "steps1", QRect(0, 340, 400, 60)) << makeItem("Tags", "tags1", QRect(0, 410, 400, 32), tags)
                  << makeItem("TabBar", "tab1", QRect(0, 450, 300, 36), tabs) << makeItem("AppBar", "bar1", QRect(0, 500, 600, 64))
                  << makeItem("Timeline", "tl1", QRect(0, 570, 300, 120));
        p.forms << f;
        ScriptModule m;
        m.name = "Modern";
        m.language = language;
        m.code = r.code;
        p.scripts << m;
        AppRuntime rt(p);
        rt.setHeadless(true);
        QTemporaryDir tmp;
        QVERIFY(QFile::copy(QStringLiteral(SGAB_TEST_DATA "/../../examples/sales_manager.db"), tmp.filePath("x.db")));
        QString err;
        QVERIFY2(rt.start(&err, tmp.filePath("x.db")), qPrintable(err));
        QVERIFY(rt.scripts()->waitForPython(20000));
        QListWidget *list = qobject_cast<QListWidget *>(rt.widget("list1"));
        QVERIFY2(list && list->count() >= 3, qPrintable(rt.outputLog().join("\n")));
        list->setCurrentRow(1);
        QVERIFY(rt.scripts()->waitForPython(20000));
        const QString who = WidgetAdapter::items(list).value(1).toString().section(QLatin1Char('|'), 0, 0);
        QCOMPARE(WidgetAdapter::text(rt.widget("av1")), who);
        QCOMPARE(WidgetAdapter::value(rt.widget("rate1")).toDouble(), 4.5);
        QCOMPARE(WidgetAdapter::value(rt.widget("ring1")).toDouble(), 72.0);
        QCOMPARE(WidgetAdapter::text(rt.widget("badge1")), QStringLiteral("Top 2"));
        QCOMPARE(rt.widgetProperty("badge1", "variant").toString(), QStringLiteral("success"));
        QCOMPARE(WidgetAdapter::currentIndex(rt.widget("steps1")), 2);
        QCOMPARE(WidgetAdapter::items(rt.widget("tl1")).value(0).toString(), QStringLiteral("Picked|now|") + who);
        WidgetAdapter::setValue(rt.widget("tags1"), QStringLiteral("Office"));
        QVERIFY(rt.scripts()->waitForPython(20000));
        QCOMPARE(WidgetAdapter::text(rt.widget("lblResult")), QStringLiteral("tags:Office:Office"));
        WidgetAdapter::setCurrentIndex(rt.widget("tab1"), 2);
        QVERIFY(rt.scripts()->waitForPython(20000));
        QCOMPARE(WidgetAdapter::text(rt.widget("lblResult")), QStringLiteral("tab:South:2:2"));
        QVERIFY(rt.scripts()->dispatch("bar1", "action", QVariantList() << "Refresh"));
        QVERIFY(rt.scripts()->waitForPython(20000));
        QCOMPARE(WidgetAdapter::text(rt.widget("lblResult")), QStringLiteral("action:Refresh"));
        QStringList errs;
        foreach (const QString &l, rt.outputLog()) if (l.startsWith("ERROR")) errs << l;
        QVERIFY2(errs.isEmpty(), qPrintable(errs.join("\n") + "\n" + r.code));
    }

    void stockManagerExample()
    {
        QTemporaryDir tmp;
        QScopedPointer<AppRuntime> rt(startExample("stock_manager", tmp));
        QVERIFY(rt);
        Database *db = rt->database();
        QCOMPARE(errorsOf(rt.data()), QString());
        // the sample data ends today-ish, whenever the app is first started
        QVERIFY(db->scalar("SELECT MAX(Date) >= date('now', '-10 days') AND MAX(Date) <= date('now', '+1 day') FROM Movements").toInt() == 1);

        // a click on a low product opens it; receiving goods raises its stock and writes the history
        QListWidget *low = qobject_cast<QListWidget *>(rt->widget("listLow"));
        QVERIFY(low && low->count() == 4);
        low->setCurrentRow(1);
        QCOMPARE(rt->currentForm(), QStringLiteral("Products"));
        const QString sku = rt->binder()->currentRecord("Products").value("SKU").toString();
        QCOMPARE(sku, QStringLiteral("SA-114"));
        QCOMPARE(WidgetAdapter::text(rt->widget("badgeStock")), QStringLiteral("Out of stock"));
        const int moves = db->scalar("SELECT COUNT(*) FROM Movements").toInt();
        WidgetAdapter::setValue(rt->widget("spnQty"), 12);
        WidgetAdapter::setText(rt->widget("txtNote"), "Order 7");
        press(rt.data(), "btnReceive");
        QCOMPARE(db->scalar("SELECT Stock FROM Products WHERE SKU = 'SA-114'").toInt(), 12);
        QCOMPARE(db->scalar("SELECT Type || Quantity || Note FROM Movements ORDER BY _id DESC LIMIT 1").toString(), QStringLiteral("In12Order 7"));
        QCOMPARE(rt->binder()->currentRecord("Products").value("SKU").toString(), sku);
        // more than there is: refused, nothing booked
        WidgetAdapter::setValue(rt->widget("spnQty"), 13);
        press(rt.data(), "btnIssue");
        QCOMPARE(db->scalar("SELECT Stock FROM Products WHERE SKU = 'SA-114'").toInt(), 12);
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Movements").toInt(), moves + 1);
        WidgetAdapter::setValue(rt->widget("spnQty"), 2);
        press(rt.data(), "btnIssue");
        QCOMPARE(db->scalar("SELECT Stock FROM Products WHERE SKU = 'SA-114'").toInt(), 10);

        // the whole order at once
        const int toOrder = db->scalar("SELECT COUNT(*) FROM Products WHERE Stock <= Reorder_Level").toInt();
        QVERIFY(toOrder >= 3);
        rt->queueAnswer(true);
        press(rt.data(), "btnReceiveAll");
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Products WHERE Stock <= Reorder_Level").toInt(), 0);
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Movements").toInt(), moves + 2 + toOrder);

        // the dialog for a new product stays open until it has a name
        inDialog(rt.data(), "ProductDialog", [&]() {
            press(rt.data(), "btnProductDialogOK");
            QVERIFY(rt->isFormOpen("ProductDialog"));
            WidgetAdapter::setText(rt->widget("txtNewName"), "Ladder");
            press(rt.data(), "btnProductDialogOK");
        }, [&]() { barAction(rt.data(), "barProducts", "New product"); });
        // its history in a second window that follows the selected product
        barAction(rt.data(), "barProducts", "History");
        QVERIFY(rt->isFormOpen("ProductWindow"));
        QCOMPARE(rt->formTitle("ProductWindow"), QStringLiteral("Ladder - history"));
        QCOMPARE(rt->binder()->currentRecord("Products").value("Name").toString(), QStringLiteral("Ladder"));
        rt->queueAnswer(tmp.filePath("stock.xlsx"));
        barAction(rt.data(), "barOverview", "Export");
        rt->queueAnswer(tmp.filePath("order.xlsx"));
        barAction(rt.data(), "barReorder", "Order list to Excel");
        WorkbookData wb;
        QString err;
        QVERIFY2(Xlsx::read(tmp.filePath("stock.xlsx"), wb, &err), qPrintable(err));
        QVERIFY(QFile::exists(tmp.filePath("order.xlsx")));
        barAction(rt.data(), "barOverview", "Stock report");
        QVERIFY(rt->lastReportHtml().contains("Reorder list"));
        QCOMPARE(errorsOf(rt.data()), QString());
    }

    void invoiceStudioExample()
    {
        QTemporaryDir tmp;
        QScopedPointer<AppRuntime> rt(startExample("invoice_studio", tmp));
        QVERIFY(rt);
        Database *db = rt->database();
        QCOMPARE(errorsOf(rt.data()), QString());
        const int before = db->scalar("SELECT COUNT(*) FROM Invoices").toInt();

        // new invoice: customer, two lines (one removed again), save
        rt->showForm("NewInvoice");
        QVERIFY(!rt->widget("btnSaveInvoice")->isEnabled());
        WidgetAdapter::setValue(rt->widget("cboCustomer"), "Trey Research");
        QVERIFY(rt->scripts()->waitForPython(20000));
        QCOMPARE(WidgetAdapter::value(rt->widget("dtDue")).toDate(), QDate::currentDate().addDays(45));
        WidgetAdapter::setValue(rt->widget("spnLineQty"), 2);
        WidgetAdapter::setValue(rt->widget("spnLinePrice"), 100.5);
        press(rt.data(), "btnAddLine");
        WidgetAdapter::setValue(rt->widget("spnLinePrice"), 7);
        press(rt.data(), "btnAddLine");
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Draft_Lines").toInt(), 2);
        rt->binder()->setCurrentRow("Draft_Lines", 1);
        qobject_cast<QTableView *>(rt->widget("gridDraft"))->selectRow(1);
        press(rt.data(), "btnRemoveLine");
        QCOMPARE(db->scalar("SELECT SUM(Quantity * Price) FROM Draft_Lines").toDouble(), 201.0);
        WidgetAdapter::setValue(rt->widget("spnTax"), 10);
        QVERIFY(rt->scripts()->waitForPython(20000));
        QVERIFY2(WidgetAdapter::text(rt->widget("lblTotals")).contains("221.10"), qPrintable(WidgetAdapter::text(rt->widget("lblTotals"))));
        press(rt.data(), "btnSaveInvoice");
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Invoices").toInt(), before + 1);
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Draft_Lines").toInt(), 0);
        QCOMPARE(db->scalar("SELECT Total FROM Invoices ORDER BY _id DESC LIMIT 1").toDouble(), 221.1);
        QVERIFY(!rt->isFormOpen("NewInvoice"));
        QCOMPARE(rt->currentForm(), QStringLiteral("Invoices"));
        QCOMPARE(WidgetAdapter::text(rt->widget("badgeStatus")), QStringLiteral("Open"));

        // PDF, paid, delete
        rt->queueAnswer(tmp.filePath("invoice.pdf"));
        press(rt.data(), "btnPdf");
        QVERIFY(QFileInfo(tmp.filePath("invoice.pdf")).size() > 1000);
        press(rt.data(), "btnPaid");               // the dialog is cancelled
        QCOMPARE(WidgetAdapter::text(rt->widget("badgeStatus")), QStringLiteral("Open"));
        inDialog(rt.data(), "PaymentDialog", [&]() { press(rt.data(), "btnPaymentDialogOK"); }, [&]() { press(rt.data(), "btnPaid"); });
        QCOMPARE(WidgetAdapter::text(rt->widget("badgeStatus")), QStringLiteral("Paid"));
        QVERIFY(!rt->widget("btnPaid")->isEnabled());
        rt->queueAnswer(true);
        press(rt.data(), "btnDeleteInvoice");
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Invoices").toInt(), before);

        rt->queueAnswer(tmp.filePath("invoices.xlsx"));
        barAction(rt.data(), "barHome", "Export");
        WorkbookData wb;
        QString err;
        QVERIFY2(Xlsx::read(tmp.filePath("invoices.xlsx"), wb, &err), qPrintable(err));
        inDialog(rt.data(), "CustomerDialog", [&]() {
            WidgetAdapter::setText(rt->widget("txtCustName"), "O'Neill");
            press(rt.data(), "btnCustomerDialogOK");
        }, [&]() { barAction(rt.data(), "barCustomers", "New customer"); });
        QCOMPARE(WidgetAdapter::text(rt->widget("cardCustomer")), QStringLiteral("O'Neill"));
        inDialog(rt.data(), "CustomerDialog", [&]() {
            QCOMPARE(WidgetAdapter::text(rt->widget("txtCustName")), QStringLiteral("O'Neill"));
            WidgetAdapter::setText(rt->widget("txtCustName"), "O'Neill & Sons");
            press(rt.data(), "btnCustomerDialogOK");
        }, [&]() { barAction(rt.data(), "barCustomers", "Edit"); });
        QCOMPARE(WidgetAdapter::text(rt->widget("cardCustomer")), QStringLiteral("O'Neill & Sons"));
        QListWidget *late = qobject_cast<QListWidget *>(rt->widget("listOverdue"));
        QVERIFY(late && late->count() > 0);
        late->setCurrentRow(0);
        QCOMPARE(WidgetAdapter::text(rt->widget("badgeStatus")), QStringLiteral("Overdue"));
        QCOMPARE(errorsOf(rt.data()), QString());
    }

    void projectTrackerExample()
    {
        QTemporaryDir tmp;
        QScopedPointer<AppRuntime> rt(startExample("project_tracker", tmp));
        QVERIFY(rt);
        Database *db = rt->database();
        if (PythonBridge::isAvailable()) QCOMPARE(errorsOf(rt.data()), QString());
        QListWidget *todo = qobject_cast<QListWidget *>(rt->widget("listTodo"));
        QListWidget *doing = qobject_cast<QListWidget *>(rt->widget("listDoing"));
        QVERIFY(todo && doing);
        const int nTodo = todo->count(), nDoing = doing->count();

        inDialog(rt.data(), "TaskDialog", [&]() {
            WidgetAdapter::setText(rt->widget("txtNewTask"), "Write the manual");
            press(rt.data(), "btnTaskDialogOK");
        }, [&]() { barAction(rt.data(), "barBoard", "New task"); });
        QCOMPARE(todo->count(), nTodo + 1);
        QCOMPARE(WidgetAdapter::text(rt->widget("cardTask")), QStringLiteral("Write the manual"));
        press(rt.data(), "btnForward");
        QCOMPARE(todo->count(), nTodo);
        QCOMPARE(doing->count(), nDoing + 1);
        WidgetAdapter::setValue(rt->widget("spnSpent"), 4);
        WidgetAdapter::setValue(rt->widget("cboWho"), "Ben Ortiz");
        press(rt.data(), "btnSaveTask");
        QCOMPARE(db->scalar("SELECT Person || Hours_Spent FROM Tasks WHERE Task = 'Write the manual'").toString(), QStringLiteral("Ben Ortiz4"));
        press(rt.data(), "btnForward");
        QVERIFY(!rt->widget("btnForward")->isEnabled());
        QVERIFY(!db->scalar("SELECT Finished FROM Tasks WHERE Task = 'Write the manual'").isNull());
        press(rt.data(), "btnBack");
        QVERIFY(db->scalar("SELECT Finished FROM Tasks WHERE Task = 'Write the manual'").isNull());
        rt->queueAnswer(true);
        press(rt.data(), "btnDeleteTask");
        QCOMPARE(doing->count(), nDoing);
        WidgetAdapter::setValue(rt->widget("cboProject"), "Mobile app");
        QVERIFY(rt->scripts()->waitForPython(20000));
        QVERIFY(todo->count() < nTodo);

        barAction(rt.data(), "barBoard", "Status report");
        QVERIFY(rt->lastReportHtml().contains("Late tasks"));
        rt->queueAnswer(tmp.filePath("projects.xlsx"));
        barAction(rt.data(), "barProjects", "Export");
        QVERIFY(QFile::exists(tmp.filePath("projects.xlsx")));
        if (PythonBridge::isAvailable()) {
            barAction(rt.data(), "barTeam", "Balance check");
            QTRY_VERIFY2(rt->widgetProperty("alertTeam", "title").toString().contains("Ben Ortiz"), qPrintable(rt->outputLog().join("\n")));
        }
        if (PythonBridge::isAvailable()) QCOMPARE(errorsOf(rt.data()), QString());
    }

    void timeClockExample()
    {
        QTemporaryDir tmp;
        QScopedPointer<AppRuntime> rt(startExample("time_clock", tmp));
        QVERIFY(rt);
        Database *db = rt->database();
        QCOMPARE(rt->currentForm(), QStringLiteral("Login"));
        QVERIFY(!rt->canOpenForm("Clock"));
        // sample weeks: only the past, no weekends
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Punches WHERE Date >= date('now', 'localtime') OR strftime('%w', Date) IN ('0', '6')").toInt(), 0);
        QVERIFY(db->scalar("SELECT MAX(Date) >= date('now', 'localtime', '-4 days') FROM Punches").toInt() == 1);

        QString err;
        QVERIFY2(rt->login("kim", "Kim-2024!", &err), qPrintable(err));
        QCOMPARE(rt->currentForm(), QStringLiteral("Clock"));
        QVERIFY(!rt->canOpenForm("Team"));
        QCOMPARE(WidgetAdapter::text(rt->widget("btnClock")), QStringLiteral("Clock in"));
        QCOMPARE(WidgetAdapter::text(rt->widget("kpiToday")), QStringLiteral("0.0 h"));
        foreach (const QVariant &r, rt->binder()->gridRows(rt->widget("gridMine"))) QVERIFY(r.toMap().contains("Hours"));
        WidgetAdapter::setText(rt->widget("txtNote"), "Early shift");
        press(rt.data(), "btnClock");
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Punches WHERE End IS NULL AND User = 'kim' AND Note = 'Early shift'").toInt(), 1);
        QCOMPARE(WidgetAdapter::text(rt->widget("btnClock")), QStringLiteral("Clock out"));
        rt->logout();

        QVERIFY2(rt->login("sam", "Sam-2024!", &err), qPrintable(err));
        QCOMPARE(WidgetAdapter::text(rt->widget("btnClock")), QStringLiteral("Clock in"));   // Sam's own state
        rt->showForm("Team");
        QCOMPARE(rt->currentForm(), QStringLiteral("Team"));
        QCOMPARE(qobject_cast<QListWidget *>(rt->widget("listIn"))->count(), 1);
        // a manager corrects a time in a dialog
        const int punch = rt->binder()->currentRecord("Punches").value("_id").toInt();
        inDialog(rt.data(), "PunchDialog", [&]() {
            WidgetAdapter::setText(rt->widget("txtStart"), "8.15");
            press(rt.data(), "btnPunchDialogOK");
            QVERIFY(rt->isFormOpen("PunchDialog"));
            WidgetAdapter::setText(rt->widget("txtStart"), "06:15");
            press(rt.data(), "btnPunchDialogOK");
        }, [&]() { barAction(rt.data(), "barTeam", "Correct a time"); });
        QCOMPARE(db->scalar(QString("SELECT Start FROM Punches WHERE _id = %1").arg(punch)).toString(), QStringLiteral("06:15"));
        rt->queueAnswer(tmp.filePath("sheet.xlsx"));
        barAction(rt.data(), "barTeam", "Time sheet to Excel");
        WorkbookData wb;
        QVERIFY2(Xlsx::read(tmp.filePath("sheet.xlsx"), wb, &err), qPrintable(err));
        QCOMPARE(wb.sheetNames(), QStringList() << "Per day" << "Entries");
        rt->logout();

        QVERIFY(rt->login("kim", "Kim-2024!", &err));
        press(rt.data(), "btnClock");
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Punches WHERE End IS NULL").toInt(), 0);
        QCOMPARE(errorsOf(rt.data()), QString());
    }

    void eventCheckinExample()
    {
        QTemporaryDir tmp;
        QScopedPointer<AppRuntime> rt(startExample("event_checkin", tmp));
        QVERIFY(rt);
        Database *db = rt->database();
        QCOMPARE(errorsOf(rt.data()), QString());
        QrScannerWidget *scan = qobject_cast<QrScannerWidget *>(rt->widget("scanTicket"));
        QVERIFY(scan);
        const int here = db->scalar("SELECT COUNT(*) FROM Guests WHERE Arrived IS NOT NULL").toInt();
        // a ticket, a three-layer badge and a coloured ticket, each saved as a picture and scanned
        for (int i = 0; i < 3; ++i) {
            press(rt.data(), "btnTry");
            QCOMPARE(db->scalar("SELECT COUNT(*) FROM Guests WHERE Arrived IS NOT NULL").toInt(), here + i + 1);
            QCOMPARE(rt->widgetProperty("alertGuest", "variant").toString(), QStringLiteral("success"));
            QCOMPARE(scan->value().startsWith('{'), i == 1);
        }
        // the second screen greets the last guest
        barAction(rt.data(), "barDesk", "Welcome screen");
        QVERIFY(rt->isFormOpen("WelcomeScreen"));
        QVERIFY(WidgetAdapter::text(rt->widget("lblWelcome")).startsWith("Welcome, "));
        // the same ticket again, then a code of something else
        const QString used = db->scalar("SELECT Ticket FROM Guests WHERE Arrived IS NOT NULL LIMIT 1").toString();
        WidgetAdapter::setText(rt->widget("txtCode"), used);
        press(rt.data(), "btnCheckIn");
        QCOMPARE(rt->widgetProperty("alertGuest", "variant").toString(), QStringLiteral("warning"));
        scan->readPicture(Qr::image("https://example.com", Qr::Style()));
        QCOMPARE(rt->widgetProperty("alertGuest", "variant").toString(), QStringLiteral("danger"));

        // the ticket follows the record, in both looks
        rt->showForm("Tickets");
        QrCodeWidget *ticket = qobject_cast<QrCodeWidget *>(rt->widget("qrTicket")), *badge = qobject_cast<QrCodeWidget *>(rt->widget("qrBadge"));
        QVERIFY(ticket && badge);
        QCOMPARE(rt->binder()->currentRecord("Guests").value("Ticket").toString(), ticket->text());
        rt->queueAnswer(db->scalar("SELECT Ticket FROM Guests WHERE _id = 5").toString());
        press(rt.data(), "btnFindQr");
        QCOMPARE(ticket->text(), db->scalar("SELECT Ticket FROM Guests WHERE _id = 5").toString());
        QVERIFY(badge->text().contains(ticket->text()));
        WidgetAdapter::setCurrentIndex(rt->widget("tabLook"), 1);
        QCOMPARE(int(ticket->codeStyle().mode), int(Qr::Color));
        rt->queueAnswer(tmp.filePath("ticket.png"));
        press(rt.data(), "btnSaveTicket");
        QCOMPARE(Qr::read(QImage(tmp.filePath("ticket.png"))).value(0).text, ticket->text());

        // the code maker, in C#
        rt->showForm("Maker");
        WidgetAdapter::setText(rt->widget("memoText"), "Hello");
        QrCodeWidget *preview = qobject_cast<QrCodeWidget *>(rt->widget("qrPreview"));
        for (int i = 0; i < 3; ++i) {
            WidgetAdapter::setCurrentIndex(rt->widget("cboMode"), i);
            QCOMPARE(int(preview->codeStyle().mode), i);
            const QString file = tmp.filePath(QString("made%1.png").arg(i));
            rt->queueAnswer(file);
            press(rt.data(), "btnSaveCode");
            WidgetAdapter::setText(rt->widget("lblReadBack"), QString());
            rt->queueAnswer(file);
            press(rt.data(), "btnReadBack");
            QCOMPARE(WidgetAdapter::text(rt->widget("lblReadBack")), QStringLiteral("Hello"));
        }
        QCOMPARE(errorsOf(rt.data()), QString());
    }

    // The sidebar app: dialogs (VBA) from the pages and from the customer window, notes in a window
    void customerDeskExample()
    {
        QTemporaryDir tmp;
        QScopedPointer<AppRuntime> rt(startExample("customer_desk", tmp));
        QVERIFY(rt);
        AppRuntime *r = rt.data();
        Database *db = r->database();
        QCOMPARE(errorsOf(r), QString());
        inDialog(r, "CustomerDialog", [&]() {
            press(r, "btnCustomerDialogOK");
            QCOMPARE(WidgetAdapter::text(r->widget("lblNameError")), QStringLiteral("Type a name."));
            WidgetAdapter::setText(r->widget("txtName"), "O'Hara");
            WidgetAdapter::setText(r->widget("txtCity"), "Cork");
            press(r, "btnCustomerDialogOK");
        }, [&]() { barAction(r, "barCustomers", "New customer"); });
        QCOMPARE(db->scalar("SELECT City FROM Customers WHERE Customer = 'O''Hara'").toString(), QStringLiteral("Cork"));
        QVERIFY(r->isFormOpen("CustomerWindow"));          // the new customer opens in a window
        QCOMPARE(r->formTitle("CustomerWindow"), QStringLiteral("O'Hara"));
        inDialog(r, "DealDialog", [&]() {
            QCOMPARE(WidgetAdapter::value(r->widget("cboDealCustomer")).toString(), QStringLiteral("O'Hara"));
            WidgetAdapter::setText(r->widget("txtDeal"), "Boat");
            WidgetAdapter::setValue(r->widget("spnAmount"), 500);
            press(r, "btnDealDialogOK");
        }, [&]() { press(r, "btnWindowDeal"); });
        QCOMPARE(db->scalar("SELECT Customer || Amount || Stage FROM Deals WHERE Deal = 'Boat'").toString(), QStringLiteral("O'Hara500.0Lead"));
        QCOMPARE(qobject_cast<QListWidget *>(r->widget("listDeals"))->count(), 1);
        inDialog(r, "TaskDialog", [&]() {
            WidgetAdapter::setText(r->widget("txtSubject"), "Say thanks");
            press(r, "btnTaskDialogOK");
        }, [&]() { press(r, "btnWindowTask"); });
        QCOMPARE(db->scalar("SELECT Customer FROM Tasks WHERE Subject = 'Say thanks'").toString(), QStringLiteral("O'Hara"));
        // renamed in the dialog: deals, tasks and the open window follow
        r->binder()->setCurrentRow("Customers", db->scalar("SELECT COUNT(*) FROM Customers").toInt() - 1);
        inDialog(r, "CustomerDialog", [&]() {
            QCOMPARE(WidgetAdapter::text(r->widget("txtCity")), QStringLiteral("Cork"));
            WidgetAdapter::setText(r->widget("txtName"), "O'Hara Ltd");
            press(r, "btnCustomerDialogOK");
        }, [&]() { press(r, "btnEditCustomer"); });
        QCOMPARE(db->scalar("SELECT Customer FROM Deals WHERE Deal = 'Boat'").toString(), QStringLiteral("O'Hara Ltd"));
        QCOMPARE(r->formTitle("CustomerWindow"), QStringLiteral("O'Hara Ltd"));
        r->queueAnswer(true);
        press(r, "btnDeleteCustomer");
        QVERIFY(!r->isFormOpen("CustomerWindow"));
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Deals WHERE Deal = 'Boat'").toInt(), 0);
        r->openWindow("Notes");
        WidgetAdapter::setText(r->widget("memoNotes"), "Buy tea");
        r->closeForm(QVariant(), "Notes");
        QCOMPARE(db->scalar("SELECT Value FROM Settings WHERE Name = 'notes'").toString(), QStringLiteral("Buy tea"));
        QCOMPARE(errorsOf(r), QString());
    }

    // The website-like app: a page per book, Back and Forward, a basket and a dialog to order
    void bookShopExample()
    {
        QTemporaryDir tmp;
        QScopedPointer<AppRuntime> rt(startExample("book_shop", tmp));
        QVERIFY(rt);
        AppRuntime *r = rt.data();
        Database *db = r->database();
        QListWidget *best = qobject_cast<QListWidget *>(r->widget("listBest")), *more = qobject_cast<QListWidget *>(r->widget("listMore"));
        QVERIFY(best && more && best->count() == 4);
        best->setCurrentRow(0);
        QCOMPARE(r->currentForm(), QStringLiteral("Book"));
        const QString first = WidgetAdapter::text(r->widget("lblTitle"));
        QCOMPARE(r->formTitle("Book"), first);
        press(r, "btnAdd");
        QCOMPARE(r->formTitle("Basket"), QStringLiteral("Basket (1)"));
        r->showForm("AllBooks");
        r->showForm("Book", "Salt and Cedar");
        press(r, "btnAdd");
        QVERIFY(r->go(-1));
        QCOMPARE(r->currentForm(), QStringLiteral("AllBooks"));
        press(r, "btnBackToShelf");                         // back once more: the first book again
        QCOMPARE(r->currentForm(), QStringLiteral("Book"));
        QCOMPARE(WidgetAdapter::text(r->widget("lblTitle")), first);
        r->showForm("Basket");
        inDialog(r, "CheckoutDialog", [&]() {
            press(r, "btnCheckoutDialogOK");
            QVERIFY(r->isFormOpen("CheckoutDialog"));
            WidgetAdapter::setText(r->widget("txtBuyer"), "Ann");
            WidgetAdapter::setText(r->widget("txtAddress"), "1 Main St");
            press(r, "btnCheckoutDialogOK");
        }, [&]() { press(r, "btnCheckout"); });
        QCOMPARE(r->currentForm(), QStringLiteral("Orders"));
        QCOMPARE(db->scalar("SELECT Name || Books FROM Orders").toString(), QStringLiteral("Ann2"));
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM Basket").toInt(), 0);
        QCOMPARE(errorsOf(r), QString());
    }

    // One dialog, opened by a button in each of the seven languages
    void windowGalleryExample()
    {
        QTemporaryDir tmp;
        QScopedPointer<AppRuntime> rt(startExample("window_gallery", tmp));
        QVERIFY(rt);
        AppRuntime *r = rt.data();
        const char *buttons[][2] = { { "btnJs", "JavaScript" }, { "btnPython", "Python" }, { "btnVba", "VBA" }, { "btnCs", "C#" }, { "btnJava", "Java" }, { "btnCpp", "C++" }, { "btnR", "R" } };
        for (int i = 0; i < 7; ++i) {
            if (i == 1 && !PythonBridge::isAvailable()) continue;
            const QString lang = QString::fromLatin1(buttons[i][1]);
            inDialog(r, "NameDialog", [&]() { press(r, "btnNameDialogOK"); }, [&]() {
                press(r, buttons[i][0]);
                QTRY_COMPARE_WITH_TIMEOUT(r->widgetProperty("cardResult", "subtitle").toString(), QString("Opened from " + lang), 20000);
            });
            QCOMPARE(WidgetAdapter::text(r->widget("cardResult")), QString("Hello Jo from " + lang));
        }
        r->openWindow("NotesWindow");
        WidgetAdapter::setText(r->widget("memoNotes"), "changed");
        r->queueAnswer(false);                              // "Close the notes?" - no
        press(r, "btnNotesClose");
        QVERIFY(r->isFormOpen("NotesWindow"));
        r->queueAnswer(true);
        press(r, "btnNotesClose");
        QVERIFY(!r->isFormOpen("NotesWindow"));
        if (PythonBridge::isAvailable()) QCOMPARE(errorsOf(r), QString());
    }

    void exampleGridsAreSetUpRight()
    {
        foreach (const QString &name, QStringList() << "stock_manager" << "invoice_studio" << "project_tracker" << "time_clock" << "event_checkin" << "customer_desk" << "book_shop") {
            QTemporaryDir tmp;
            QScopedPointer<AppRuntime> rt(startExample(name, tmp));
            QVERIFY(rt);
            foreach (const QString &w, rt->widgetNames()) {
                DataGridView *g = qobject_cast<DataGridView *>(rt->widget(w));
                if (!g || !g->model()) continue;
                QCOMPARE(g->ruleErrors().join("; "), QString());
                const QStringList names = g->columnNames();
                foreach (const GridColumn &c, GridColumn::parse(rt->widgetProperty(w, "columnSettings").toString()))
                    if (!names.isEmpty()) QVERIFY2(names.contains(c.name), qPrintable(name + " " + w + ": " + c.name + " is not in " + names.join(", ")));
            }
        }
    }

    // An unknown icon name would show as an empty tile
    void exampleIconsExist()
    {
        const QDir dir(QStringLiteral(SGAB_TEST_DATA "/../../examples"));
        foreach (const QString &f, dir.entryList(QStringList() << "*.sgab")) {
            Project p;
            QString err;
            QVERIFY2(Project::load(dir.filePath(f), p, &err), qPrintable(err));
            foreach (const FormModel &form, p.forms) foreach (const WidgetItem &w, form.widgets) {
                QStringList icons(w.props.value("icon").toString());
                icons << form.icon;
                if (w.type == "AppBar") foreach (const QString &a, w.props.value("actions").toStringList()) icons << a.section('|', 1, 1);
                foreach (const QString &i, icons) QVERIFY2(i.isEmpty() || !IconSet::resolve(i).isEmpty(), qPrintable(f + " " + w.name + " " + i));
            }
        }
    }

    // Forms fill a window that is larger than their design; scripts keep working in designed positions.
    void formsFillLargeWindows()
    {
        QTemporaryDir tmp;
        AppRuntime *rt = startExample("stock_manager", tmp);
        QVERIFY(rt);
        QHash<QString, QRect> designed;
        foreach (const QString &n, rt->widgetNames()) designed.insert(n, rt->widget(n)->geometry());
        foreach (const QString &f, rt->formNames()) {
            rt->fitForm(f, QSize(1900, 940));
            QCOMPARE(rt->form(f)->size(), QSize(1900, 940));
            const QList<QWidget *> all = rt->form(f)->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
            for (int i = 0; i < all.size(); ++i) {
                QVERIFY2(rt->form(f)->rect().contains(all[i]->geometry()), qPrintable(all[i]->objectName()));
                for (int k = 0; k < i; ++k)
                    if (designed.contains(all[i]->objectName()) && designed.contains(all[k]->objectName()) &&
                        !designed[all[i]->objectName()].intersects(designed[all[k]->objectName()]))
                        QVERIFY2(!all[i]->geometry().intersects(all[k]->geometry()), qPrintable(all[i]->objectName() + " " + all[k]->objectName()));
            }
        }
        QCOMPARE(rt->widget("barOverview")->width(), 1900);
        QVERIFY(rt->widget("gridProducts")->height() > designed["gridProducts"].height() + 100);
        QCOMPARE(rt->widget("btnReceive")->height(), designed["btnReceive"].height());
        QCOMPARE(rt->widgetProperty("gridProducts", "width").toInt(), designed["gridProducts"].width());
        QVERIFY(rt->setWidgetProperty("btnReceive", "x", designed["btnReceive"].x() + 1));
        QCOMPARE(rt->widgetProperty("btnReceive", "x").toInt(), designed["btnReceive"].x() + 1);
        QVERIFY(rt->widget("btnReceive")->x() > designed["btnReceive"].x() + 100);
        const QRect stretched = rt->widget("badgeStock")->geometry();
        QVERIFY(rt->setWidgetProperty("badgeStock", "variant", "danger"));
        QCOMPARE(rt->widget("badgeStock")->geometry(), stretched);
        rt->fitForm("Products", QSize(600, 400));   // a smaller window scrolls
        QCOMPARE(rt->widget("gridProducts")->geometry(), designed["gridProducts"]);
        delete rt;
    }

private:
    // Runs one of the example apps on a copy of its database and uses it the way a person would.
    AppRuntime *startExample(const QString &name, QTemporaryDir &tmp)
    {
        const QString dir = QStringLiteral(SGAB_TEST_DATA "/../../examples/") + name;
        Project p;
        QString err;
        if (!Project::load(dir + ".sgab", p, &err)) { qWarning("%s", qPrintable(err)); return 0; }
        QFile::copy(dir + ".db", tmp.filePath("app.db"));
        QFile::setPermissions(tmp.filePath("app.db"), QFile::ReadOwner | QFile::WriteOwner);
        AppRuntime *rt = new AppRuntime(p);
        rt->setHeadless(true);
        if (!rt->start(&err, tmp.filePath("app.db")) || !rt->scripts()->waitForPython(20000)) { qWarning("%s", qPrintable(err)); delete rt; return 0; }
        return rt;
    }
    static QString errorsOf(AppRuntime *rt)
    {
        QStringList l;
        foreach (const QString &s, rt->outputLog()) if (s.startsWith(QLatin1String("ERROR"))) l << s;
        return l.join("\n");
    }
    static void press(AppRuntime *rt, const char *button)
    {
        QPushButton *b = qobject_cast<QPushButton *>(rt->widget(button));
        QVERIFY2(b && b->isEnabled(), button);
        b->click();
        QVERIFY(rt->scripts()->waitForPython(20000));
    }
    // Runs open() for real (not headless); a timer plays the person in the dialog that it opens
    static void inDialog(AppRuntime *rt, const QString &form, const std::function<void()> &person, const std::function<void()> &open)
    {
        rt->setHeadless(false);
        bool done = false;
        QTimer t;
        t.setInterval(10);
        connect(&t, &QTimer::timeout, rt, [&]() {
            if (done || !rt->isFormOpen(form) || !rt->formWindow(form)->isVisible()) return;
            done = true;
            t.stop();
            person();
            if (rt->isFormOpen(form)) rt->closeForm(QVariant(), form);       // a check failed: do not wait for ever
        });
        t.start();
        open();
        rt->setHeadless(true);
        QVERIFY2(done, qPrintable(form));
    }
    static void barAction(AppRuntime *rt, const char *bar, const char *action)
    {
        AppBarWidget *w = qobject_cast<AppBarWidget *>(rt->widget(bar));
        QVERIFY2(w, bar);
        emit w->actionClicked(QLatin1String(action));
        QVERIFY(rt->scripts()->waitForPython(20000));
    }
    void runExampleChecks(const Project &p)
    {
        QString dir = QStringLiteral(SGAB_TEST_DATA "/../../examples");
        QString err;
        QTemporaryDir tmp;
        QString db = tmp.filePath("example.db");
        QVERIFY(QFile::copy(dir + "/sales_manager.db", db));
        AppRuntime *rt = new AppRuntime(p);
        rt->setHeadless(true);
        QVERIFY2(rt->start(&err, db), qPrintable(err));
        QVERIFY(rt->scripts()->waitForPython(20000));
        QCOMPARE(rt->formNames().size(), 6);
        // the sample data has dirty region names ("east ", "south ") that the VBA check fixes
        QCOMPARE(WidgetAdapter::items(rt->widget("cboRegion")).size(), 7);
        // filter by region (JavaScript)
        WidgetAdapter::setCurrentIndex(rt->widget("cboRegion"), 1);
        QVERIFY(rt->scripts()->waitForPython(20000));
        QVERIFY(rt->binder()->gridRows(rt->widget("gridSales")).size() < 240);
        WidgetAdapter::setCurrentIndex(rt->widget("cboRegion"), 0);
        QVERIFY(rt->scripts()->waitForPython(20000));
        QCOMPARE(rt->binder()->gridRows(rt->widget("gridSales")).size(), 240);
        // VBA data check, answering "yes" to the confirmation
        rt->queueAnswer(true);
        QVERIFY(rt->scripts()->dispatch("btnCheckData", "clicked"));
        QVERIFY(rt->scripts()->waitForPython(20000));
        QCOMPARE(rt->database()->scalar("SELECT COUNT(*) FROM Sales WHERE Sales_Rep IS NULL OR Sales_Rep = ''").toInt(), 0);
        QVERIFY(WidgetAdapter::text(rt->widget("console1")).contains("missing sales rep"));
        QCOMPARE(WidgetAdapter::items(rt->widget("cboRegion")).size(), 5);   // (All) + 4 clean regions
        QVERIFY2(WidgetAdapter::text(rt->widget("console1")).contains("Regions now: (All), East, North, South, West"), qPrintable(WidgetAdapter::text(rt->widget("console1"))));
        QCOMPARE(rt->widget("kpiMissing")->findChildren<QLabel *>().last()->text(), QStringLiteral("0"));
        // C# targets
        QVERIFY(rt->scripts()->dispatch("btnTargets", "clicked"));
        QVERIFY(rt->scripts()->waitForPython(20000));
        QVERIFY2(WidgetAdapter::text(rt->widget("console1")).contains("North"), qPrintable(WidgetAdapter::text(rt->widget("console1"))));
        // Java recalculation on the bound record
        rt->binder()->setCurrentRow("Sales", 3);
        QVERIFY(rt->scripts()->dispatch("btnRecalc", "clicked"));
        QVERIFY(rt->scripts()->waitForPython(20000));
        QVariantMap rec = rt->binder()->currentRecord("Sales");
        QVERIFY(qAbs(rec.value("Amount").toDouble() - rec.value("Quantity").toDouble() * rec.value("Unit_Price").toDouble()) < 0.01);
        // C++ insights
        QVERIFY(rt->scripts()->dispatch("btnInsights", "clicked"));
        QVERIFY(rt->scripts()->waitForPython(20000));
        QVERIFY(WidgetAdapter::items(rt->widget("lstInsights")).size() > 2);
        QCOMPARE(rt->currentForm(), QStringLiteral("Reports"));
        // Sheets form: the source workbook shown directly, a custom sheet, a VBA macro on it
        SpreadsheetWidget *wbView = qobject_cast<SpreadsheetWidget *>(rt->widget("ssWorkbook"));
        QVERIFY(wbView && wbView->sheetCount() >= 2);
        QVERIFY(wbView->sheetNames().contains("Sales"));
        qobject_cast<QPushButton *>(rt->widget("btnRebuildSheets"))->click();       // regions were cleaned above
        QVERIFY(rt->scripts()->waitForPython(20000));
        QCOMPARE(rt->database()->scalar("SELECT COUNT(*) FROM RegionSummary").toInt(), 4);
        qobject_cast<QPushButton *>(rt->widget("btnMarkTargets"))->click();         // VBA macro
        QVERIFY(rt->scripts()->waitForPython(20000));
        QVERIFY2(rt->database()->scalar("SELECT COUNT(*) FROM RegionSummary WHERE Status = '-'").toInt() == 0, qPrintable(rt->outputLog().join("\n")));
        QVERIFY(rt->database()->scalar("SELECT COUNT(*) FROM RegionSummary WHERE Status = 'OK' OR Status LIKE 'BELOW%' OR Status = 'no target'").toInt() == 4);
        SpreadsheetWidget *sumView = qobject_cast<SpreadsheetWidget *>(rt->widget("ssSummary"));
        QVERIFY(sumView && sumView->rowCount(0) == 5);
        QVERIFY(sumView->cell(0, 1, 4).toString() != QStringLiteral("-"));
        QVERIFY(qobject_cast<GaugeWidget *>(rt->widget("gaugeTarget"))->value() > 10);
        QVERIFY(qobject_cast<PivotTableWidget *>(rt->widget("pivotRegionCategory"))->rowCount() == 5);
        // Team form: the modern widgets bound to SQL and reacting to each other (Team module, any language)
        QListWidget *reps = qobject_cast<QListWidget *>(rt->widget("listReps"));
        QVERIFY(reps && reps->count() >= 4);
        QVERIFY(WidgetAdapter::value(rt->widget("ringTeam")).toDouble() > 10);
        QVERIFY(WidgetAdapter::text(rt->widget("lblTeamTotal")).startsWith(QStringLiteral("$ ")));
        reps->setCurrentRow(1);
        QVERIFY(rt->scripts()->waitForPython(20000));
        const QString second = WidgetAdapter::items(reps).value(1).toString().section(QLatin1Char('|'), 0, 0);
        QVERIFY2(!second.isEmpty() && WidgetAdapter::text(rt->widget("avRep")) == second,
                 qPrintable(second + " / " + WidgetAdapter::text(rt->widget("avRep")) + "\n" + rt->outputLog().join("\n")));
        QVERIFY(WidgetAdapter::value(rt->widget("rateRep")).toDouble() >= 1);
        QVERIFY2(WidgetAdapter::value(rt->widget("ringRep")).toDouble() > 0, qPrintable(rt->outputLog().join("\n")));
        QVERIFY(!WidgetAdapter::text(rt->widget("badgeRep")).isEmpty());
        WidgetAdapter::setCurrentIndex(rt->widget("tabRegion"), 1);          // North
        QVERIFY(rt->scripts()->waitForPython(20000));
        QCOMPARE(WidgetAdapter::items(rt->widget("crumbTeam")).value(2).toString(), QStringLiteral("North"));
        QVERIFY(reps->count() >= 1);
        WidgetAdapter::setCurrentIndex(rt->widget("tabRegion"), 0);
        QVERIFY(rt->scripts()->waitForPython(20000));
        QCOMPARE(WidgetAdapter::items(rt->widget("crumbTeam")).value(2).toString(), QStringLiteral("All regions"));
        // JavaScript report into the report view
        QVERIFY(rt->scripts()->dispatch("btnBuildReport", "clicked"));
        QVERIFY(rt->scripts()->waitForPython(20000));
        QVERIFY(qobject_cast<QTextBrowser *>(rt->widget("reportView1"))->toHtml().contains("Sales performance"));
        // R statistics: the numbers are those of the R program
        QVERIFY(rt->scripts()->dispatch("btnStatistics", "clicked"));
        QVERIFY(rt->scripts()->waitForPython(20000));
        const QString statistics = qobject_cast<QTextBrowser *>(rt->widget("reportView1"))->toPlainText();
        foreach (const QString &want, QStringList() << "Half of the orders are between $ 100.47 and $ 3,382.50." << "Correlation of quantity and amount: 0.37." << "per month." << "Std. deviation")
            QVERIFY2(statistics.contains(want), qPrintable(want + "\n" + statistics + "\n" + rt->outputLog().join("\n")));
        // Python top products
        if (PythonBridge::isAvailable()) {
            QVERIFY(rt->scripts()->dispatch("btnTopProducts", "clicked"));
            QVERIFY(rt->scripts()->waitForPython(20000));
            QVERIFY2(WidgetAdapter::text(rt->widget("console1")).contains("Top 5 products"), qPrintable(rt->outputLog().join("\n")));
        }
        QString log = rt->outputLog().join("\n");
        QVERIFY2(!log.contains("ERROR"), qPrintable(log));
        delete rt;
    }

private slots:
    // The per-language snippets shown in README.md must actually work.
    void formCodeRoundTrip()
    {
        // every form of the example project survives generate -> apply unchanged
        Project p;
        QString err;
        QVERIFY2(Project::load(QStringLiteral(SGAB_TEST_DATA "/../../examples/sales_manager.sgab"), p, &err), qPrintable(err));
        foreach (const FormModel &f, p.forms) {
            FormModel g = f;
            g.widgets.clear();
            QString code = FormCode::generate(f);
            int line = 0;
            QVERIFY2(FormCode::apply(code, g, &err, &line), qPrintable(err + "\n" + code));
            QCOMPARE(g.widgets.size(), f.widgets.size());
            for (int i = 0; i < f.widgets.size(); ++i) {
                QCOMPARE(g.widgets.at(i).name, f.widgets.at(i).name);
                QCOMPARE(g.widgets.at(i).type, f.widgets.at(i).type);
                QCOMPARE(g.widgets.at(i).geometry, f.widgets.at(i).geometry);
                QCOMPARE(FormCode::generate(g), code);   // stable
            }
            QCOMPARE(g.title, f.title);
            QCOMPARE(g.width, f.width);
        }
        // loops, object syntax, display names, errors
        FormModel f;
        QVERIFY(FormCode::apply("form({title:'T', width: 640, height: 480});\n"
                                "for (var r = 0; r < 2; r++) for (var c = 0; c < 3; c++) add('LineEdit', 'cell' + r + c, c * 100, r * 30, 90, 24);\n"
                                "add({ type: 'Drop-down List', name: 'cbo', x: 5, y: 200, width: 150, height: 26, items: ['a','b'] });\n", f, &err));
        QCOMPARE(f.widgets.size(), 7);
        QCOMPARE(f.title, QStringLiteral("T"));
        QCOMPARE(f.widgets.at(5).geometry, QRect(200, 30, 90, 24));
        QCOMPARE(f.widgets.last().type, QStringLiteral("ComboBox"));
        QCOMPARE(f.widgets.last().props.value("items").toStringList(), QStringList() << "a" << "b");
        QVERIFY(!f.widgets.last().props.contains("x"));
        int line = 0;
        FormModel bad;
        QVERIFY(!FormCode::apply("add('Button','b',0,0,10,10);\nadd('Button','b',0,0,10,10);", bad, &err));
        QVERIFY(err.contains("twice"));
        QVERIFY(!FormCode::apply("var x = 1;\nadd('Button',;", bad, &err, &line));
        QCOMPARE(line, 2);
    }

    // ------------------------------------------------------------ spreadsheet + new widgets
    void spreadsheetShowsWorkbooks_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("code");
        QTest::newRow("javascript") << "javascript" <<
            "function btnCalc_clicked() {\n"
            "  var ss = app.createWidget('Spreadsheet', 'ss', 10, 10, 500, 300);\n"
            "  ss.load(['%1', '%2']);\n"
            "  ss.selectSheet('Budget');\n"
            "  ss.setCell('D3', 999);\n"
            "  ss.setCell(3, 1, 'Changed');\n"
            "  lblResult.text = ss.sheets().length + '|' + ss.cell('B2', 'Budget') + '|' + ss.cell(1, 1, 3) + '|' + ss.rowCount('Budget');\n"
            "  ss.toTable('CustomBudget', 'Budget');\n"
            "  ss.save('%3');\n"
            "}\n";
        QTest::newRow("vba") << "vba" <<
            "Sub btnCalc_Click()\n"
            "  Dim ss\n"
            "  Set ss = app.CreateWidget(\"Spreadsheet\", \"ss\", 10, 10, 500, 300)\n"
            "  ss.Load Array(\"%1\", \"%2\")\n"
            "  ss.SelectSheet \"Budget\"\n"
            "  ss.SetCell \"D3\", 999\n"
            "  ss.SetCell 3, 1, \"Changed\"\n"
            "  lblResult.Text = UBound(ss.Sheets()) + 1 & \"|\" & ss.Cell(\"B2\", \"Budget\") & \"|\" & ss.Cell(1, 1, 3) & \"|\" & ss.RowCount(\"Budget\")\n"
            "  ss.ToTable \"CustomBudget\", \"Budget\"\n"
            "  ss.Save \"%3\"\n"
            "End Sub\n";
        QTest::newRow("python") << "python" <<
            "def btnCalc_clicked():\n"
            "    ss = app.createWidget('Spreadsheet', 'ss', 10, 10, 500, 300)\n"
            "    ss.load(['%1', '%2'])\n"
            "    ss.selectSheet('Budget')\n"
            "    ss.setCell('D3', 999)\n"
            "    ss.setCell(3, 1, 'Changed')\n"
            "    lblResult.text = '%d|%s|%s|%d' % (len(ss.sheets()), ss.cell('B2', 'Budget'), ss.cell(1, 1, 3), ss.rowCount('Budget'))\n"
            "    ss.toTable('CustomBudget', 'Budget')\n"
            "    ss.save('%3')\n";
    }

    void spreadsheetShowsWorkbooks()
    {
        QFETCH(QString, language);
        QFETCH(QString, code);
        if (language == "python" && !PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        // file A: two tabs, a title row merged across 4 columns; file B: one tab
        WorkbookData a, b;
        SheetData s1; s1.name = "Budget";
        s1.rows << (QVariantList() << "Budget 2026" << QVariant() << QVariant() << QVariant())
                << (QVariantList() << "Dept" << "Q1" << "Q2" << "Total")
                << (QVariantList() << "Sales" << 100.0 << 120.0 << 220.0)
                << (QVariantList() << "Ops" << 50.0 << 55.0 << 105.0);
        s1.merges << QRect(0, 0, 4, 1);
        SheetData s2; s2.name = "Notes";
        s2.rows << (QVariantList() << "Note") << (QVariantList() << "Check Q2");
        a.sheets << s1 << s2;
        SheetData s3; s3.name = "Staff";
        s3.rows << (QVariantList() << "Name" << "Dept") << (QVariantList() << "Ann" << "Sales");
        b.sheets << s3;
        QString fa = m_tmp.filePath("budget.xlsx"), fb = m_tmp.filePath("staff.xlsx"), out = m_tmp.filePath("saved_" + language + ".xlsx");
        QVERIFY(Xlsx::write(fa, a, false));
        QVERIFY(Xlsx::write(fb, b, false));
        ScriptModule m;
        m.language = language;
        m.name = "Sheets";
        m.code = code.arg(fa, fb, out);
        AppRuntime *rt = makeRuntime(QList<ScriptModule>() << m);
        QVERIFY(rt->scripts()->dispatch("btnCalc", "clicked"));
        if (language == "python") QVERIFY(rt->scripts()->waitForPython(20000));
        QApplication::processEvents();
        QString log = rt->outputLog().join("\n");
        QVERIFY2(!log.contains("ERROR"), qPrintable(log + "\n" + rt->scripts()->translatedSource("Sheets")));
        SpreadsheetWidget *sw = qobject_cast<SpreadsheetWidget *>(rt->widget("ss"));
        QVERIFY(sw);
        QCOMPARE(sw->sheetCount(), 3);                       // every tab of both files
        QCOMPARE(sw->sheetNames().at(2), QStringLiteral("staff.xlsx / Staff"));
        QCOMPARE(sw->sheetData(0).merges.value(0), QRect(0, 0, 4, 1));   // merged title shown as a span
        QCOMPARE(qobject_cast<QLabel *>(rt->widget("lblResult"))->text(), QStringLiteral("3|Q1|Name|4"));
        QCOMPARE(sw->cell(0, 2, 3).toDouble(), 999.0);
        QCOMPARE(sw->cell(0, 2, 0).toString(), QStringLiteral("Changed"));
        // sheet -> SQLite table (title row skipped, header detected)
        QVERIFY(rt->database()->tables().contains("CustomBudget"));
        QCOMPARE(rt->database()->scalar("SELECT Total FROM CustomBudget WHERE Dept = 'Ops'").toDouble(), 105.0);
        // saved workbook keeps all tabs and the merge
        WorkbookData back;
        QVERIFY(Xlsx::read(out, back));
        QCOMPARE(back.sheets.size(), 3);
        QCOMPARE(back.sheets.first().merges.size(), 1);
        QCOMPARE(back.sheets.first().cell(2, 3).toDouble(), 999.0);
        QCOMPARE(rt->database()->scalar("SELECT Total FROM CustomBudget WHERE Dept = 'Changed'").toDouble(), 999.0);
        delete rt;
    }

    void newWidgetsBindToData()
    {
        QVariantMap pivot; pivot["bindTable"] = "Sales"; pivot["rowField"] = "Region"; pivot["columnField"] = "Product"; pivot["valueField"] = "Amount";
        QVariantMap tree; tree["bindTable"] = "Sales"; tree["groupColumns"] = "Region, Product";
        QVariantMap gauge; gauge["bindQuery"] = "SELECT COUNT(*) FROM Sales"; gauge["maximum"] = 100.0;
        QVariantMap lcd; lcd["bindQuery"] = "SELECT COUNT(*) FROM Sales";
        QVariantMap sheet; sheet["bindTable"] = "Sales";
        QVariantMap tog; tog["text"] = "Active";
        ScriptModule m;
        m.code = "function pvt_selected(r, c, v) { lblResult.text = r + '/' + c + '=' + v; }\n"
                 "function btnCalc_clicked() { tgl.checked = true; dial1.value = 42; tm1.value = '13:45'; dt1.value = '2026-03-04 08:30';\n"
                 "  fp1.text = 'a.xlsx;b.xlsx'; lblResult.text = [tgl.checked, dial1.value, tm1.value, dt1.value, fp1.value, g1.value, tree1.items.length > 3].join('|'); }\n";
        AppRuntime *rt = makeRuntime(QList<ScriptModule>() << m, QList<WidgetItem>()
            << makeItem("PivotTable", "pvt", QRect(10, 600, 400, 200), pivot) << makeItem("TreeView", "tree1", QRect(420, 600, 200, 200), tree)
            << makeItem("Gauge", "g1", QRect(630, 600, 200, 140), gauge) << makeItem("LcdNumber", "lcd1", QRect(630, 750, 140, 50), lcd)
            << makeItem("Spreadsheet", "sheet1", QRect(10, 820, 400, 200), sheet) << makeItem("ToggleSwitch", "tgl", QRect(420, 820, 140, 26), tog)
            << makeItem("Dial", "dial1", QRect(420, 850, 90, 90)) << makeItem("TimeEdit", "tm1", QRect(520, 850, 100, 26))
            << makeItem("DateTimeEdit", "dt1", QRect(520, 880, 170, 26)) << makeItem("FilePicker", "fp1", QRect(520, 910, 250, 26))
            << makeItem("Hyperlink", "lnk1", QRect(520, 940, 140, 24)));
        int rows = rt->database()->scalar("SELECT COUNT(*) FROM Sales").toInt();
        PivotTableWidget *pv = qobject_cast<PivotTableWidget *>(rt->widget("pvt"));
        QVERIFY(pv && pv->rowCount() > 1 && pv->columnCount() > 2);
        // grand total (bottom-right) equals SUM(Amount)
        double sum = rt->database()->scalar("SELECT SUM(Amount) FROM Sales").toDouble();
        QCOMPARE(qRound(pv->item(pv->rowCount() - 1, pv->columnCount() - 1)->data(Qt::UserRole).toDouble()), qRound(sum));
        TreeViewWidget *tv = qobject_cast<TreeViewWidget *>(rt->widget("tree1"));
        QVERIFY(tv && tv->topLevelItemCount() == rt->database()->scalar("SELECT COUNT(DISTINCT Region) FROM Sales").toInt());
        QCOMPARE(qobject_cast<GaugeWidget *>(rt->widget("g1"))->value(), double(rows));
        QCOMPARE(qobject_cast<QLCDNumber *>(rt->widget("lcd1"))->value(), double(rows));
        SpreadsheetWidget *sw = qobject_cast<SpreadsheetWidget *>(rt->widget("sheet1"));
        QVERIFY(sw && sw->sheetCount() == 1 && sw->rowCount(0) == rows + 1);
        QVERIFY(rt->scripts()->dispatch("btnCalc", "clicked"));
        QString log = rt->outputLog().join("\n");
        QVERIFY2(!log.contains("ERROR"), qPrintable(log));
        QCOMPARE(qobject_cast<QLabel *>(rt->widget("lblResult"))->text(),
                 QStringLiteral("true|42|13:45:00|2026-03-04T08:30:00|a.xlsx;b.xlsx|%1|true").arg(rows));
        emit pv->cellPicked("North", "Widget", 5.0);
        QCOMPARE(qobject_cast<QLabel *>(rt->widget("lblResult"))->text(), QStringLiteral("North/Widget=5"));
        delete rt;
    }

    // ------------------------------------------------------------ custom sheets
    void formulaTranslation()
    {
        bool agg = false;
        QString err;
        QCOMPARE(SheetBuilder::formulaToSql("=ROUND([Amount] * 1.2, 2)", &agg), QStringLiteral("ROUND(\"Amount\" * 1.2, 2)"));
        QVERIFY(!agg);
        QCOMPARE(SheetBuilder::formulaToSql("=IF([Qty] > 10, \"Big\", \"Small\")"), QStringLiteral("(CASE WHEN \"Qty\" > 10 THEN 'Big' ELSE 'Small' END)"));
        QCOMPARE(SheetBuilder::formulaToSql("=[First] & \" \" & [Last]"), QStringLiteral("\"First\" || ' ' || \"Last\""));
        QCOMPARE(SheetBuilder::formulaToSql("=SUM([Sales.Amount])", &agg), QStringLiteral("SUM(\"Sales\".\"Amount\")"));
        QVERIFY(agg);
        QCOMPARE(SheetBuilder::formulaToSql("Region <> 'North' AND YEAR([Date]) = 2024"),
                 QStringLiteral("\"Region\" <> 'North' AND CAST(strftime('%Y', \"Date\") AS INTEGER) = 2024"));
        QVERIFY(SheetBuilder::formulaToSql("=FOO([a])", 0, &err).isEmpty());
        QVERIFY(err.contains("FOO"));
        QVERIFY(SheetBuilder::formulaToSql("=ROUND([a], 2", 0, &err).isEmpty());
    }

    void customSheetFromManySources_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("code");
        QTest::newRow("javascript") << "javascript" <<
            "function btnCalc_clicked() {\n"
            "  var n = db.buildSheet({ name: 'RegionScore', from: 'Sales', joins: [{ table: 'Targets', on: 'Region = Region' }],\n"
            "    columns: [ { expr: '[Sales.Region]' }, { title: 'Orders', expr: '=COUNT()' }, { title: 'Revenue', expr: '=ROUND(SUM([Amount]), 2)' },\n"
            "               { title: 'Target', expr: '=MAX([Q1] + [Q2] + [Q3] + [Q4])' } ],\n"
            "    filter: '[Amount] > 0', sort: 'Revenue desc' });\n"
            "  lblResult.text = n + '|' + db.customSheets().length;\n"
            "}\n";
        QTest::newRow("vba") << "vba" <<
            "Sub btnCalc_Click()\n"
            "  Dim d, n\n"
            "  d = \"{\"\"name\"\":\"\"RegionScore\"\",\"\"from\"\":\"\"Sales\"\",\"\"joins\"\":[{\"\"table\"\":\"\"Targets\"\",\"\"on\"\":\"\"Region = Region\"\"}],\"\"columns\"\":[\" & _\n"
            "      \"{\"\"expr\"\":\"\"[Sales.Region]\"\"},{\"\"title\"\":\"\"Orders\"\",\"\"expr\"\":\"\"=COUNT()\"\"},{\"\"title\"\":\"\"Revenue\"\",\"\"expr\"\":\"\"=ROUND(SUM([Amount]), 2)\"\"},\" & _\n"
            "      \"{\"\"title\"\":\"\"Target\"\",\"\"expr\"\":\"\"=MAX([Q1] + [Q2] + [Q3] + [Q4])\"\"}],\"\"filter\"\":\"\"[Amount] > 0\"\",\"\"sort\"\":\"\"Revenue desc\"\"}\"\n"
            "  n = db.BuildSheet(d)\n"
            "  lblResult.Text = n & \"|\" & (UBound(db.CustomSheets()) + 1)\n"
            "End Sub\n";
        QTest::newRow("python") << "python" <<
            "def btnCalc_clicked():\n"
            "    n = db.buildSheet({'name': 'RegionScore', 'from': 'Sales', 'joins': [{'table': 'Targets', 'on': 'Region = Region'}],\n"
            "        'columns': [{'expr': '[Sales.Region]'}, {'title': 'Orders', 'expr': '=COUNT()'}, {'title': 'Revenue', 'expr': '=ROUND(SUM([Amount]), 2)'},\n"
            "                    {'title': 'Target', 'expr': '=MAX([Q1] + [Q2] + [Q3] + [Q4])'}],\n"
            "        'filter': '[Amount] > 0', 'sort': 'Revenue desc'})\n"
            "    lblResult.text = '%s|%d' % (n, len(db.customSheets()))\n";
    }

    void customSheetFromManySources()
    {
        QFETCH(QString, language);
        QFETCH(QString, code);
        if (language == "python" && !PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        ScriptModule m;
        m.language = language;
        m.name = "Custom";
        m.code = code;
        QVariantMap grid;
        grid["bindTable"] = "RegionScore";
        AppRuntime *rt = makeRuntime(QList<ScriptModule>() << m, QList<WidgetItem>() << makeItem("DataGrid", "gridScore", QRect(10, 600, 400, 200), grid));
        Database *db = rt->database();
        int logStart = rt->outputLog().size();   // (the grid's "table does not exist yet" note comes before the build)
        QVERIFY(rt->scripts()->dispatch("btnCalc", "clicked"));
        if (language == "python") QVERIFY(rt->scripts()->waitForPython(20000));
        QApplication::processEvents();
        QString log = rt->outputLog().mid(logStart).join("\n");
        QVERIFY2(!log.contains("ERROR"), qPrintable(log + "\n" + rt->scripts()->translatedSource("Custom")));
        int regions = db->scalar("SELECT COUNT(DISTINCT Region) FROM Sales WHERE Amount > 0").toInt();
        QCOMPARE(qobject_cast<QLabel *>(rt->widget("lblResult"))->text(), QStringLiteral("%1|1").arg(regions));
        // a real table: columns in the chosen order, joined target, sorted by revenue
        QCOMPARE(db->columnNames("RegionScore"), QStringList() << "Region" << "Orders" << "Revenue" << "Target");
        QueryResult r = db->query("SELECT Region, Orders, Revenue, Target FROM RegionScore ORDER BY _id");
        QCOMPARE(r.rows.size(), regions);
        for (int i = 1; i < r.rows.size(); ++i) QVERIFY(r.rows.at(i - 1).at(2).toDouble() >= r.rows.at(i).at(2).toDouble());
        QString top = r.rows.first().first().toString();
        QCOMPARE(r.rows.first().at(1).toInt(), db->scalar("SELECT COUNT(*) FROM Sales WHERE Amount > 0 AND Region = ?", QVariantList() << top).toInt());
        QVariant target = db->scalar("SELECT Q1 + Q2 + Q3 + Q4 FROM Targets WHERE Region = ?", QVariantList() << top);
        if (target.isValid() && !target.isNull()) QCOMPARE(r.rows.first().at(3).toDouble(), target.toDouble());
        // widgets bound to the sheet show it
        QTableView *g = qobject_cast<QTableView *>(rt->widget("gridScore"));
        QVERIFY(g && g->model() && g->model()->rowCount() == regions);
        // source data changes -> rebuild keeps the sheet current; export to Excel works
        db->exec("UPDATE Sales SET Amount = Amount + 1000 WHERE Region = ?", QVariantList() << top);
        QVERIFY(SheetBuilder::rebuildAll(*db) == 1);
        QVERIFY(db->scalar("SELECT Revenue FROM RegionScore WHERE Region = ?", QVariantList() << top).toDouble() > r.rows.first().at(2).toDouble());
        QString xl = m_tmp.filePath("custom_" + language + ".xlsx");
        QVERIFY(Importer::exportTables(*db, QStringList() << "RegionScore", xl));
        WorkbookData wb;
        QVERIFY(Xlsx::read(xl, wb));
        QCOMPARE(wb.sheets.first().rows.first().first().toString(), QStringLiteral("Region"));
        // imported tables are never overwritten
        SheetDefinition bad;
        bad.name = "Targets";
        bad.from = "Sales";
        QString err;
        QCOMPARE(SheetBuilder::build(*db, bad, &err), -1);
        QVERIFY(err.contains("already exists"));
        delete rt;
    }

    // ------------------------------------------------------------ VBA macros on sheets
    void vbaMacrosDriveSheets()
    {
        // a custom sheet (table) and a Spreadsheet widget showing an Excel file
        WorkbookData wb;
        SheetData s; s.name = "Budget";
        s.rows << (QVariantList() << "Dept" << "Q1" << "Q2" << "Total")
               << (QVariantList() << "Sales" << 100.0 << 120.0 << QVariant())
               << (QVariantList() << "Ops" << 50.0 << 55.0 << QVariant())
               << (QVariantList() << "IT" << 70.0 << 30.0 << QVariant());
        wb.sheets << s;
        QString file = m_tmp.filePath("macro_budget.xlsx");
        QVERIFY(Xlsx::write(file, wb, false));
        ScriptModule m;
        m.language = "vba";
        m.name = "Macros";
        m.code =
            "Sub FillTotals()\n"
            "    Dim ws, r, lastRow\n"
            "    Set ws = Worksheets(\"Budget\")\n"
            "    lastRow = ws.Cells(ws.Rows.Count, 1).End(xlUp).Row\n"
            "    For r = 2 To lastRow\n"
            "        ws.Cells(r, 4) = ws.Cells(r, 2).Value + ws.Cells(r, 3).Value\n"
            "    Next r\n"
            "    ws.Range(\"A\" & (lastRow + 1)).Value = \"Sum\"\n"
            "    ws.Range(\"D\" & (lastRow + 1)).Value = Application.WorksheetSum(ws.Range(\"D2:D\" & lastRow))\n"
            "End Sub\n"
            "Sub RegionReport()\n"
            "    Dim ws, total, c\n"
            "    Set ws = Worksheets(\"RegionTotals\")\n"
            "    total = 0\n"
            "    For Each c In ws.Range(\"B2:B\" & ws.UsedRange.Rows.Count)\n"
            "        total = total + c.Value\n"
            "    Next c\n"
            "    ws.Cells(2, 1).Value = UCase(ws.Cells(2, 1).Value)\n"
            "    lblResult.Caption = ws.Name & \"|\" & ws.UsedRange.Rows.Count & \"|\" & Round(total, 2) & \"|\" & ActiveSheet.Name & \"|\" & Range(\"B3\").Value\n"
            "End Sub\n"
            "Function Application_WorksheetSum(rng)\n"
            "End Function\n";
        // Application.WorksheetSum is not Excel: replace with a plain loop helper
        m.code.replace("Application.WorksheetSum(ws.Range(\"D2:D\" & lastRow))", "SumRange(ws.Range(\"D2:D\" & lastRow))");
        m.code.replace("Function Application_WorksheetSum(rng)\nEnd Function\n",
                       "Function SumRange(rng)\n    Dim c, t\n    t = 0\n    For Each c In rng\n        t = t + c.Value\n    Next c\n    SumRange = t\nEnd Function\n");
        QVariantMap sheet;
        sheet["filePath"] = file;
        QVariantMap btn;
        btn["action"] = "runMacro";
        btn["actionArg"] = "FillTotals";
        AppRuntime *rt = makeRuntime(QList<ScriptModule>() << m, QList<WidgetItem>()
            << makeItem("Spreadsheet", "ssBudget", QRect(10, 600, 400, 200), sheet) << makeItem("Button", "btnMacro", QRect(420, 600, 120, 30), btn));
        Database *db = rt->database();
        SheetDefinition d;
        d.name = "RegionTotals";
        d.from = "Sales";
        SheetColumn c1; c1.expr = "[Region]";
        SheetColumn c2; c2.title = "Revenue"; c2.expr = "=ROUND(SUM([Amount]), 2)";
        d.columns << c1 << c2;
        d.sort = "Region";
        QString err;
        QVERIFY2(SheetBuilder::build(*db, d, &err) > 0, qPrintable(err));
        // macro bound to a button
        qobject_cast<QPushButton *>(rt->widget("btnMacro"))->click();
        QString log = rt->outputLog().join("\n");
        QVERIFY2(!log.contains("ERROR"), qPrintable(log + "\n" + rt->scripts()->translatedSource("Macros")));
        SpreadsheetWidget *sw = qobject_cast<SpreadsheetWidget *>(rt->widget("ssBudget"));
        QCOMPARE(sw->cell(0, 1, 3).toDouble(), 220.0);
        QCOMPARE(sw->cell(0, 3, 3).toDouble(), 100.0);
        QCOMPARE(sw->cell(0, 4, 0).toString(), QStringLiteral("Sum"));
        QCOMPARE(sw->cell(0, 4, 3).toDouble(), 425.0);
        // macro run from code on a custom sheet (a table): reads, loops, writes back to the database
        QVERIFY(rt->runMacro("RegionReport"));
        log = rt->outputLog().join("\n");
        QVERIFY2(!log.contains("ERROR"), qPrintable(log + "\n" + rt->scripts()->translatedSource("Macros")));
        int regions = db->scalar("SELECT COUNT(*) FROM RegionTotals").toInt();
        double total = db->scalar("SELECT ROUND(SUM(Revenue), 2) FROM RegionTotals").toDouble();
        QString first = db->scalar("SELECT Region FROM RegionTotals ORDER BY _id LIMIT 1").toString();
        QCOMPARE(first, first.toUpper());
        QString label = qobject_cast<QLabel *>(rt->widget("lblResult"))->text();
        QVERIFY2(label.contains("|"), qPrintable(rt->scripts()->translatedSource("Macros")));
        QStringList parts = label.split('|');
        QCOMPARE(parts.value(0), QStringLiteral("RegionTotals"));
        QCOMPARE(parts.value(1).toInt(), regions + 1);
        QCOMPARE(parts.value(2).toDouble(), total);
        QCOMPARE(parts.value(3), QStringLiteral("Budget"));            // ActiveSheet = the Spreadsheet widget's tab
        QCOMPARE(parts.value(4).toDouble(), 50.0);                      // Range("B3") on the active sheet
        QVERIFY(!rt->runMacro("NoSuchMacro"));
        QList<QPair<QString, QString> > macros = ScriptHost::macros(QList<ScriptModule>() << m);
        QCOMPARE(macros.size(), 2);   // SumRange(rng) takes a parameter, so it is not a macro
        QCOMPARE(macros.first().second, QStringLiteral("FillTotals"));
        delete rt;
    }

    // ------------------------------------------------------------ flexible Excel layouts
    void flexibleImportLayouts()
    {
        Database db;
        QVERIFY(db.open(":memory:"));
        // title row, two header rows ("2024" merged over Q1/Q2), a region merged down 2 rows, notes below a blank row
        SheetData s;
        s.name = "Report";
        s.rows << (QVariantList() << "Quarterly report" << QVariant() << QVariant() << QVariant())
               << QVariantList()
               << (QVariantList() << "Region" << "Rep" << "2024" << QVariant())
               << (QVariantList() << QVariant() << QVariant() << "Q1" << "Q2")
               << (QVariantList() << "North" << "Ann" << 10.0 << 20.0)
               << (QVariantList() << QVariant() << "Bob" << 30.0 << 40.0)
               << (QVariantList() << "South" << "Cid" << 50.0 << 60.0)
               << QVariantList()
               << (QVariantList() << "Note: preliminary" << QVariant() << QVariant() << QVariant());
        s.merges << QRect(0, 0, 4, 1) << QRect(2, 2, 2, 1) << QRect(0, 4, 1, 2) << QRect(0, 2, 1, 2) << QRect(1, 2, 1, 2);
        ImportOptions o;
        o.tableName = "Quarterly";
        o.range = "A3:D9";
        o.headerRows = 2;
        o.stopAtBlankRow = true;
        ImportResult r = Importer::importSheet(db, s, o, "report.xlsx");
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.columns, QStringList() << "Region" << "Rep" << "c_2024_Q1" << "c_2024_Q2");   // names may not start with a digit
        QCOMPARE(r.rows, 3);
        QCOMPARE(db.scalar("SELECT Region FROM Quarterly WHERE Rep = 'Bob'").toString(), QStringLiteral("North"));   // merged cell filled
        QCOMPARE(db.scalar("SELECT SUM(c_2024_Q2) FROM Quarterly").toDouble(), 120.0);
        // many files and tabs combined into one table with their source
        WorkbookData a, b;
        SheetData j; j.name = "Jan"; j.rows << (QVariantList() << "Item" << "Qty") << (QVariantList() << "Pen" << 3.0);
        SheetData f; f.name = "Feb"; f.rows << (QVariantList() << "Item" << "Qty" << "Price") << (QVariantList() << "Ink" << 2.0 << 9.5);
        a.sheets << j << f;
        SheetData m; m.name = "Mar"; m.rows << (QVariantList() << "Monthly sales") << QVariantList() << (QVariantList() << "Item" << "Qty") << (QVariantList() << "Pad" << 7.0);
        b.sheets << m;
        QString fa = m_tmp.filePath("q1a.xlsx"), fb = m_tmp.filePath("q1b.xlsx");
        QVERIFY(Xlsx::write(fa, a));
        QVERIFY(Xlsx::write(fb, b));
        QList<Importer::SheetRef> refs;
        Importer::SheetRef r1; r1.file = fa; r1.sheet = "Jan";
        Importer::SheetRef r2; r2.file = fa; r2.sheet = "Feb";
        Importer::SheetRef r3; r3.file = fb; r3.sheet = "Mar";
        refs << r1 << r2 << r3;
        ImportOptions co;
        co.addSourceColumns = true;
        QString err;
        QList<ImportResult> res = Importer::importCombined(db, refs, "AllMonths", co, &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(res.size(), 3);
        QCOMPARE(db.scalar("SELECT COUNT(*) FROM AllMonths").toInt(), 3);
        QCOMPARE(db.scalar("SELECT Price FROM AllMonths WHERE Item = 'Ink'").toDouble(), 9.5);          // column added by a later sheet
        QCOMPARE(db.scalar("SELECT _sheet FROM AllMonths WHERE Item = 'Pad'").toString(), QStringLiteral("Mar"));
        QCOMPARE(db.scalar("SELECT _file FROM AllMonths WHERE Item = 'Pad'").toString(), QStringLiteral("q1b.xlsx"));
    }

    void readmeExamples_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("code");
        QTest::newRow("javascript") << "javascript" << QString::fromUtf8(
            "function cboRegion_changed(value) {\n"
            "    grid1.setFilter(value === \"(All)\" ? \"\" : \"Region = '\" + value + \"'\");\n"
            "    lblTotal.text = \"Total: \" + db.scalar(\"SELECT SUM(Amount) FROM Sales WHERE Region = ?\", [value]);\n"
            "}\n");
        QTest::newRow("python") << "python" << QString::fromUtf8(
            "def cboRegion_changed(value):\n"
            "    grid1.setFilter('' if value == '(All)' else \"Region = '%s'\" % value)\n"
            "    lblTotal.text = 'Total: %s' % db.scalar('SELECT SUM(Amount) FROM Sales WHERE Region = ?', [value])\n");
        QTest::newRow("vba") << "vba" << QString::fromUtf8(
            "Sub cboRegion_Change(ByVal value)\n"
            "    If value = \"(All)\" Then grid1.SetFilter \"\" Else grid1.SetFilter \"Region = '\" & value & \"'\"\n"
            "    lblTotal.Text = \"Total: \" & Format(db.Scalar(\"SELECT SUM(Amount) FROM Sales WHERE Region = ?\", Array(value)), \"#,##0.00\")\n"
            "End Sub\n");
        QTest::newRow("csharp") << "csharp" << QString::fromUtf8(
            "void cboRegion_Changed(string value) {\n"
            "    grid1.SetFilter(value == \"(All)\" ? \"\" : $\"Region = '{value}'\");\n"
            "    lblTotal.Text = string.Format(\"Total: {0:N2}\", db.Scalar(\"SELECT SUM(Amount) FROM Sales WHERE Region = ?\", new List<object> { value }));\n"
            "}\n");
        QTest::newRow("java") << "java" << QString::fromUtf8(
            "void cboRegion_changed(String value) {\n"
            "    grid1.setFilter(value.equals(\"(All)\") ? \"\" : \"Region = '\" + value + \"'\");\n"
            "    lblTotal.setText(String.format(\"Total: %.2f\", db.scalar(\"SELECT SUM(Amount) FROM Sales\")));\n"
            "}\n");
        QTest::newRow("cpp") << "cpp" << QString::fromUtf8(
            "void cboRegion_changed(std::string value) {\n"
            "    grid1->setFilter(value == \"(All)\" ? \"\" : \"Region = '\" + value + \"'\");\n"
            "    lblTotal->setText(\"Total: \" + std::to_string(db.scalar(\"SELECT SUM(Amount) FROM Sales\")));\n"
            "}\n");
        QTest::newRow("r") << "r" << QString::fromUtf8(
            "cboRegion_changed <- function(value) {\n"
            "    grid1$setFilter(if (value == \"(All)\") \"\" else paste0(\"Region = '\", value, \"'\"))\n"
            "    total <- db$scalar(\"SELECT SUM(Amount) FROM Sales WHERE Region = ?\", list(value))\n"
            "    lblTotal$text <- paste(\"Total:\", format(total, nsmall = 2, big.mark = \",\"))\n"
            "}\n");
    }

    void readmeExamples()
    {
        QFETCH(QString, language);
        QFETCH(QString, code);
        if (language == "python" && !PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        ScriptModule m;
        m.language = language;
        m.name = "Readme";
        m.code = code;
        AppRuntime *rt = makeRuntime(QList<ScriptModule>() << m,
                                     QList<WidgetItem>() << makeItem("ComboBox", "cboRegion", QRect(0, 0, 100, 24))
                                                         << makeItem("Label", "lblTotal", QRect(0, 30, 200, 24)));
        QVERIFY2(rt->scripts()->dispatch("cboRegion", "changed", QVariantList() << "North"), qPrintable(rt->scripts()->translatedSource("Readme")));
        if (language == "python") QVERIFY(rt->scripts()->waitForPython(20000));
        QString log = rt->outputLog().join("\n");
        QVERIFY2(!log.contains("ERROR"), qPrintable(log + "\n" + rt->scripts()->translatedSource("Readme")));
        QString text = qobject_cast<QLabel *>(rt->widget("lblTotal"))->text();
        QVERIFY2(text.startsWith("Total: ") && text.size() > 8, qPrintable(text));
        int north = rt->database()->scalar("SELECT COUNT(*) FROM Sales WHERE Region = 'North'").toInt();
        QCOMPARE(rt->binder()->gridRows(rt->widget("grid1")).size(), north);
        delete rt;
    }

    // Code is in control: every language can create, change, move and remove widgets at run time.
    void codeBuildsUi_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("code");
        QTest::newRow("javascript") << "javascript" << QString::fromUtf8(
            "function btnCalc_clicked() {\n"
            "    var b = app.createWidget('Button', 'btnNew', 10, 400, 120, 30, {text: 'Created'});\n"
            "    b.x = 50; b.fontSize = 14; b.set('bold', true);\n"
            "    app.createWidget({type: 'KpiCard', name: 'kpiNew', x: 200, y: 400, title: 'Rows', bindQuery: 'SELECT COUNT(*) FROM Sales'});\n"
            "    lblResult.text = b.text + '|' + b.x;\n"
            "    app.removeWidget('txtInput');\n"
            "}\n"
            "function btnNew_clicked() { lblResult.text = 'new button works'; }\n");
        QTest::newRow("python") << "python" << QString::fromUtf8(
            "def btnCalc_clicked():\n"
            "    b = app.createWidget('Button', 'btnNew', 10, 400, 120, 30, {'text': 'Created'})\n"
            "    b.x = 50\n"
            "    b.fontSize = 14\n"
            "    app.createWidget({'type': 'KpiCard', 'name': 'kpiNew', 'x': 200, 'y': 400, 'title': 'Rows', 'bindQuery': 'SELECT COUNT(*) FROM Sales'})\n"
            "    lblResult.text = '%s|%d' % (b.text, b.x)\n"
            "    app.removeWidget('txtInput')\n"
            "\n"
            "def btnNew_clicked():\n"
            "    lblResult.text = 'new button works'\n");
        QTest::newRow("vba") << "vba" << QString::fromUtf8(
            "Sub btnCalc_Click()\n"
            "    Dim b\n"
            "    Set b = app.CreateWidget(\"Button\", \"btnNew\", 10, 400, 120, 30)\n"
            "    b.Text = \"Created\"\n"
            "    b.Left = 50\n"
            "    b.FontSize = 14\n"
            "    app.CreateWidget \"KpiCard\", \"kpiNew\", 200, 400\n"
            "    kpiNew.Set \"bindQuery\", \"SELECT COUNT(*) FROM Sales\"\n"
            "    kpiNew.Title = \"Rows\"\n"
            "    lblResult.Text = b.Text & \"|\" & b.Left\n"
            "    app.RemoveWidget \"txtInput\"\n"
            "End Sub\n"
            "Sub btnNew_Click()\n"
            "    lblResult.Text = \"new button works\"\n"
            "End Sub\n");
        QTest::newRow("csharp") << "csharp" << QString::fromUtf8(
            "void btnCalc_Click() {\n"
            "    var b = app.CreateWidget(\"Button\", \"btnNew\", 10, 400, 120, 30);\n"
            "    b.Text = \"Created\";\n"
            "    b.Left = 50;\n"
            "    b.FontSize = 14;\n"
            "    var k = app.CreateWidget(\"KpiCard\", \"kpiNew\", 200, 400);\n"
            "    k.Set(\"bindQuery\", \"SELECT COUNT(*) FROM Sales\");\n"
            "    k.Title = \"Rows\";\n"
            "    lblResult.Text = b.Text + \"|\" + b.Left;\n"
            "    app.RemoveWidget(\"txtInput\");\n"
            "}\n"
            "void btnNew_Click() { lblResult.Text = \"new button works\"; }\n");
        QTest::newRow("java") << "java" << QString::fromUtf8(
            "void btnCalc_clicked() {\n"
            "    Widget b = app.createWidget(\"Button\", \"btnNew\", 10, 400, 120, 30);\n"
            "    b.setText(\"Created\");\n"
            "    b.set(\"x\", 50);\n"
            "    b.set(\"fontSize\", 14);\n"
            "    Widget k = app.createWidget(\"KpiCard\", \"kpiNew\", 200, 400);\n"
            "    k.set(\"bindQuery\", \"SELECT COUNT(*) FROM Sales\");\n"
            "    k.setTitle(\"Rows\");\n"
            "    lblResult.setText(b.getText() + \"|\" + b.get(\"x\"));\n"
            "    app.removeWidget(\"txtInput\");\n"
            "}\n"
            "void btnNew_clicked() { lblResult.setText(\"new button works\"); }\n");
        QTest::newRow("cpp") << "cpp" << QString::fromUtf8(
            "void btnCalc_clicked() {\n"
            "    auto b = app.createWidget(\"Button\", \"btnNew\", 10, 400, 120, 30);\n"
            "    b->setText(\"Created\");\n"
            "    b->move(50, 400);\n"
            "    b->set(\"fontSize\", 14);\n"
            "    auto k = app.createWidget(\"KpiCard\", \"kpiNew\", 200, 400);\n"
            "    k->set(\"bindQuery\", \"SELECT COUNT(*) FROM Sales\");\n"
            "    k->setTitle(\"Rows\");\n"
            "    lblResult->setText(b->getText() + \"|\" + std::to_string(b->get(\"x\")));\n"
            "    app.removeWidget(\"txtInput\");\n"
            "}\n"
            "void btnNew_clicked() { lblResult->setText(\"new button works\"); }\n");
        QTest::newRow("r") << "r" << QString::fromUtf8(
            "btnCalc_clicked <- function() {\n"
            "    b <- app$createWidget(\"Button\", \"btnNew\", 10, 400, 120, 30, list(text = \"Created\"))\n"
            "    b$x <- 50\n"
            "    b$fontSize <- 14\n"
            "    app$createWidget(list(type = \"KpiCard\", name = \"kpiNew\", x = 200, y = 400, title = \"Rows\", bindQuery = \"SELECT COUNT(*) FROM Sales\"))\n"
            "    lblResult$text <- paste(b$text, b$x, sep = \"|\")\n"
            "    app$removeWidget(\"txtInput\")\n"
            "}\n"
            "btnNew_clicked <- function() lblResult$text <- \"new button works\"\n");
    }

    void codeBuildsUi()
    {
        QFETCH(QString, language);
        QFETCH(QString, code);
        if (language == "python" && !PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        ScriptModule m;
        m.language = language;
        m.name = "UiCode";
        m.code = code;
        AppRuntime *rt = makeRuntime(QList<ScriptModule>() << m);
        QVERIFY(rt->scripts()->dispatch("btnCalc", "clicked"));
        if (language == "python") QVERIFY(rt->scripts()->waitForPython(20000));
        QApplication::processEvents();
        QString log = rt->outputLog().join("\n");
        QVERIFY2(!log.contains("ERROR"), qPrintable(log + "\n" + rt->scripts()->translatedSource("UiCode")));
        QPushButton *b = qobject_cast<QPushButton *>(rt->widget("btnNew"));
        QVERIFY2(b, qPrintable(log));
        QCOMPARE(b->text(), QStringLiteral("Created"));
        QCOMPARE(b->x(), 50);
        QCOMPARE(b->font().pointSize(), 14);
        QCOMPARE(qobject_cast<QLabel *>(rt->widget("lblResult"))->text(), QStringLiteral("Created|50"));
        KpiCard *k = qobject_cast<KpiCard *>(rt->widget("kpiNew"));
        QVERIFY(k);
        QCOMPARE(k->title(), QStringLiteral("Rows"));
        QCOMPARE(k->valueText(), QString::number(rt->database()->scalar("SELECT COUNT(*) FROM Sales").toInt()));
        QVERIFY(rt->widget("txtInput") == 0);
        // the widget created by code fires its own handler
        b->click();
        if (language == "python") QVERIFY(rt->scripts()->waitForPython(20000));
        QCOMPARE(qobject_cast<QLabel *>(rt->widget("lblResult"))->text(), QStringLiteral("new button works"));
        delete rt;
    }
};

QTEST_MAIN(TestSgab)
#include "test_main.moc"
