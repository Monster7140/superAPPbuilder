// Tests of the AI app designer: the app spec compiler and validator, the built-in planner (no model),
// the model path against a mock llama-server, and the designer window (preview, try it, apply, undo).
#include <QtTest>
#include <QAbstractButton>
#include <QComboBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QSpinBox>
#include <QTableView>
#include <QStandardPaths>
#include <QTemporaryDir>

#include "aidesignerdialog.h"
#include "appdesigner.h"
#include "appspec.h"
#include "codeconverter.h"
#include "codepanel.h"
#include "database.h"
#include "designercanvas.h"
#include "formcode.h"
#include "mainwindow.h"
#include "runtime.h"
#include "scripthost.h"
#include "widgetfactory.h"
#include "widgetregistry.h"

static QString examples() { return QStringLiteral(SGAB_TEST_DATA "/../../examples"); }

static const WidgetItem *widget(const FormModel &f, const QString &name)
{
    foreach (const WidgetItem &w, f.widgets) if (w.name == name) return &w;
    return 0;
}

static QStringList names(const FormModel &f)
{
    QStringList n;
    foreach (const WidgetItem &w, f.widgets) n << w.name;
    return n;
}

static QStringList errors(AppRuntime &rt)
{
    QStringList e;
    foreach (const QString &l, rt.outputLog()) if (l.startsWith("ERROR")) e << l;
    return e;
}

class TestAiDesigner : public QObject {
    Q_OBJECT
    QTemporaryDir m_tmp;
    Database m_db;
    Project m_project;

    QString copyDb()
    {
        static int n = 0;
        QString p = m_tmp.filePath(QStringLiteral("d%1.db").arg(++n));
        QFile::copy(examples() + "/sales_manager.db", p);
        QFile::setPermissions(p, QFile::ReadOwner | QFile::WriteOwner);
        return p;
    }

    // Every compiled form must be accepted by the designer's own APIs: unique names, known
    // types and properties, valid layout code round trip, and code that compiles.
    void checkValid(const AppSpec::Compiled &c)
    {
        QVERIFY2(c.ok, qPrintable(c.errors.join("; ")));
        QSet<QString> seen;
        foreach (const WidgetItem &w, c.form.widgets) {
            QVERIFY2(WidgetRegistry::instance().type(w.type), qPrintable(w.type));
            QVERIFY2(!seen.contains(w.name.toLower()), qPrintable("duplicate " + w.name));
            seen.insert(w.name.toLower());
            const WidgetType *t = WidgetRegistry::instance().type(w.type);
            foreach (const QString &k, w.props.keys()) QVERIFY2(t->prop(k), qPrintable(w.type + "." + k));
            QVERIFY(w.geometry.width() > 0 && w.geometry.height() > 0);
            QVERIFY2(w.geometry.right() < c.form.width && w.geometry.bottom() < c.form.height, qPrintable(w.name));
        }
        // the layout code API reads it back unchanged
        FormModel back = c.form;
        QString err;
        QVERIFY2(FormCode::apply(FormCode::generate(c.form), back, &err), qPrintable(err));
        QCOMPARE(back.widgets.size(), c.form.widgets.size());
        // the code compiles in the script engine
        QJSEngine e;
        QJSValue v = e.evaluate(QStringLiteral("(function(){\n%1\n})").arg(c.code));
        QVERIFY2(!v.isError(), qPrintable(v.toString() + "\n" + c.code));
        // and the spec is stored in it
        QVERIFY(!AppSpec::specFromCode(c.code).isEmpty());
    }

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName("SGAB-AiDesigner-Tests");
        QSettings().clear();
        qputenv("SGAB_AI_DIR", m_tmp.filePath("no-ai-pack").toLocal8Bit());   // no AI pack: built-in designer
        QVERIFY(m_db.open(copyDb()));
        QString err;
        QVERIFY2(Project::load(examples() + "/sales_manager.sgab", m_project, &err), qPrintable(err));
    }

    void helpers()
    {
        QStringList cols = QStringList() << "Customer" << "City" << "Credit_Limit" << "Unit_Price" << "Sales_Rep";
        QCOMPARE(AppSpec::closestName("custmer", cols), QStringLiteral("Customer"));
        QCOMPARE(AppSpec::closestName("credit limit", cols), QStringLiteral("Credit_Limit"));
        QCOMPARE(AppSpec::closestName("unitprice", cols), QStringLiteral("Unit_Price"));
        QCOMPARE(AppSpec::closestName("price", cols), QStringLiteral("Unit_Price"));
        QCOMPARE(AppSpec::closestName("customers", cols), QStringLiteral("Customer"));
        QCOMPARE(AppSpec::closestName("zebra", cols), QString());
        QCOMPARE(AppSpec::widgetTypeFor("text box"), QStringLiteral("LineEdit"));
        QCOMPARE(AppSpec::widgetTypeFor("drop down"), QStringLiteral("ComboBox"));
        QCOMPARE(AppSpec::widgetTypeFor("Data Grid"), QStringLiteral("DataGrid"));
        QCOMPARE(AppSpec::widgetTypeFor("chekbox"), QStringLiteral("CheckBox"));
        QCOMPARE(AppSpec::widgetTypeFor("hologram"), QString());
        QCOMPARE(AppSpec::identifier("new customer!"), QStringLiteral("NewCustomer"));
        QCOMPARE(AppSpec::identifier("2024 sales"), QStringLiteral("Form2024Sales"));
    }

    void parseModelAnswers()
    {
        QString err;
        QCOMPARE(AppSpec::parse("```json\n{\"title\": \"A\", \"items\": []}\n```").value("title").toString(), QStringLiteral("A"));
        QCOMPARE(AppSpec::parse("Here it is: {\"a\": 1, \"b\": [1, 2,],} thanks").value("a").toInt(), 1);
        QCOMPARE(AppSpec::parse("{\"a\": \"x // not a comment\" // a comment\n}").value("a").toString(), QStringLiteral("x // not a comment"));
        // cut off in the middle (max tokens): what is complete is kept
        QJsonObject cut = AppSpec::parse("{\"title\": \"T\", \"items\": [{\"kind\": \"grid\"}, {\"kind\": \"chart\", \"labelColumn\": \"Reg");
        QCOMPARE(cut.value("title").toString(), QStringLiteral("T"));
        QVERIFY(AppSpec::parse("no json here", &err).isEmpty());
        QVERIFY(!err.isEmpty());
        // the grammar schema is a valid JSON schema object
        QJsonObject s = AppSpec::jsonSchema();
        QCOMPARE(s.value("type").toString(), QStringLiteral("object"));
        QVERIFY(s.value("properties").toObject().contains("items"));
        QVERIFY(AppSpec::guide().contains("KpiCard"));   // the widget catalog is in the prompt
    }

    void compileRepairsAndValidates()
    {
        // what a small model might answer: wrong names everywhere
        QJsonObject spec = QJsonDocument::fromJson(
            "{"
            "\"title\": \"Sales overview\", \"table\": \"sale\", \"mode\": \"view\","
            "\"items\": ["
            "{\"kind\": \"kpi\", \"title\": \"Revenue\", \"valueColumn\": \"amont\", \"aggregate\": \"total\"},"
            "{\"kind\": \"chrat\", \"labelColumn\": \"regon\", \"valueColumn\": \"Amount\", \"chartType\": \"donut\"},"
            "{\"kind\": \"widget\", \"type\": \"Hologram\"},"
            "{\"kind\": \"widget\", \"type\": \"slidr\", \"name\": \"sldLevel\", \"props\": {\"maximun\": 50, \"orientation\": \"vertcal\", \"nonsense\": 1}},"
            "{\"kind\": \"field\", \"column\": \"NoSuchColumn\"},"
            "{\"kind\": \"button\", \"text\": \"Broken\", \"action\": \"custom\", \"code\": \"if (x > { oops\"},"
            "{\"kind\": \"grid\", \"filter\": \"DROP TABLE Sales\"},"
            "{\"kind\": \"search\"}"
            "]}").object();
        AppSpec::Compiled c = AppSpec::compile(spec, &m_db, m_project);
        checkValid(c);
        QCOMPARE(c.spec.value("table").toString(), QStringLiteral("Sales"));
        const WidgetItem *kpi = 0, *chart = 0, *grid = 0, *slider = 0;
        foreach (const WidgetItem &w, c.form.widgets) {
            if (w.type == "KpiCard") kpi = &w;
            if (w.type == "Chart") chart = &w;
            if (w.type == "DataGrid") grid = &w;
            if (w.type == "Slider") slider = &w;
        }
        QVERIFY(kpi && chart && grid && slider);
        QCOMPARE(kpi->props.value("bindQuery").toString(), QStringLiteral("SELECT SUM(\"Amount\") FROM \"Sales\""));
        QVERIFY2(chart->props.value("bindQuery").toString().contains("\"Region\""), qPrintable(chart->props.value("bindQuery").toString() + c.fixes.join("|")));
        QCOMPARE(chart->props.value("chartType").toString(), QStringLiteral("pie"));
        QVERIFY(grid->props.value("filter").toString().isEmpty());        // the bad condition was dropped
        QCOMPARE(slider->name, QStringLiteral("sldLevel"));
        QCOMPARE(slider->props.value("maximum").toInt(), 50);
        QCOMPARE(slider->props.value("orientation").toString(), QStringLiteral("vertical"));
        QVERIFY(!slider->props.contains("nonsense"));
        QVERIFY(!c.code.contains("oops"));                // broken code never reaches the app
        QString fixes = c.fixes.join("\n");
        QVERIFY2(fixes.contains("Hologram") && fixes.contains("NoSuchColumn") && fixes.contains("Broken"), qPrintable(fixes));
        // each widget's query runs
        foreach (const WidgetItem &w, c.form.widgets) {
            QString q = w.props.value("bindQuery").toString();
            if (!q.isEmpty()) QVERIFY2(m_db.query(q).ok(), qPrintable(q));
        }

        // nothing usable at all: a clear error, no form
        QJsonObject empty;
        empty["items"] = QJsonArray() << QJsonObject{{"kind", "teleporter"}};
        AppSpec::Compiled e = AppSpec::compile(empty, &m_db, m_project);
        QVERIFY(!e.ok);
        QVERIFY(!e.errors.isEmpty());
    }

    void namesAreUniqueInTheProject()
    {
        // the example already has lblTitle, gridSales, ... on its own forms
        QJsonObject spec = AppPlanner::plan("sales list with search", QJsonObject(), &m_db, m_project, 0, 0);
        AppSpec::Compiled c = AppSpec::compile(spec, &m_db, m_project);
        checkValid(c);
        QStringList existing = m_project.widgetNames();
        foreach (const FormModel &f, m_project.forms) existing << f.name;
        foreach (const WidgetItem &w, c.form.widgets)
            foreach (const QString &n, existing) QVERIFY2(n.compare(w.name, Qt::CaseInsensitive) != 0, qPrintable(w.name));
    }

    void plannerUnderstandsMisspelledRequests_data()
    {
        QTest::addColumn<QString>("request");
        QTest::addColumn<QString>("table");
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QStringList>("types");
        QTest::newRow("add form") << "I want a form to add new custmers with name, city and credit limt, name is requird" << "Customers" << "add"
                                  << (QStringList() << "LineEdit" << "SpinBox" << "Button");
        QTest::newRow("dashboard") << "sales dashbord with totl amount and a chart by regoin" << "Sales" << "view"
                                   << (QStringList() << "KpiCard" << "Chart" << "ComboBox" << "DataGrid");
        QTest::newRow("list") << "list of sales with serch and filter by product, export to excel" << "Sales" << "view"
                              << (QStringList() << "SearchBox" << "ComboBox" << "DataGrid" << "ExcelExport");
        QTest::newRow("edit") << "edit custmers" << "Customers" << "edit" << (QStringList() << "RecordNavigator" << "CheckBox" << "DataGrid");
        QTest::newRow("calc") << "order entry with product, quantity, unit price and total = quantity * unit price" << "Sales" << "add"
                              << (QStringList() << "SpinBox" << "DoubleSpinBox" << "Label");
    }

    void plannerUnderstandsMisspelledRequests()
    {
        QFETCH(QString, request);
        QFETCH(QString, table);
        QFETCH(QString, mode);
        QFETCH(QStringList, types);
        QString reply;
        QStringList understood;
        QJsonObject spec = AppPlanner::plan(request, QJsonObject(), &m_db, m_project, &reply, &understood);
        AppSpec::Compiled c = AppSpec::compile(spec, &m_db, m_project);
        checkValid(c);
        QCOMPARE(c.spec.value("table").toString(), table);
        QCOMPARE(c.spec.value("mode").toString(), mode);
        QStringList have;
        foreach (const WidgetItem &w, c.form.widgets) have << w.type;
        foreach (const QString &t, types) QVERIFY2(have.contains(t), qPrintable(t + " missing in " + have.join(",")));
        QVERIFY(!reply.isEmpty());
        if (QTest::currentDataTag() == QLatin1String("add form")) {
            QVERIFY2(understood.join(",").contains("Customers"), qPrintable(understood.join(",")));
            QVERIFY(c.code.contains("db.insert(\"Customers\""));
            QVERIFY(c.code.contains("\"Credit_Limit\""));
            QVERIFY(c.code.contains("Please fill in Customer"));   // "name is required" -> the Customer column
        }
        if (QTest::currentDataTag() == QLatin1String("calc")) QVERIFY2(c.code.contains(QRegularExpression("Number\\(spnQuantity\\d*\\.value\\) \\* Number\\(numUnitPrice\\d*\\.value\\)")), qPrintable(c.code));
    }

    void plannerRefinesByChat()
    {
        AppDesigner d(&m_db);
        d.setProject(&m_project);
        d.setUseModel(false);
        DesignResult r = d.request("form to add customers with city and segment and a list");
        QVERIFY(r.ok);
        QCOMPARE(r.engine, QStringLiteral("builtin"));
        r = d.request("add a delete buton");
        QVERIFY2(r.ok, qPrintable(r.reply));
        QVERIFY(r.compiled.code.contains("db.remove(\"Customers\""));
        r = d.request("add a pie chart by segment");
        QVERIFY(r.ok);
        bool pie = false;
        foreach (const WidgetItem &w, r.compiled.form.widgets) if (w.type == "Chart" && w.props.value("chartType") == "pie") pie = true;
        QVERIFY(pie);
        r = d.request("make city requird");
        QVERIFY(r.ok);
        QVERIFY(r.compiled.code.contains("Please fill in City"));
        r = d.request("remove the clear button");
        QVERIFY(r.ok);
        QVERIFY(!r.compiled.code.contains("btnClear_clicked"));
        r = d.request("call it 'Customer desk'");
        QVERIFY(r.ok);
        QCOMPARE(r.compiled.form.title, QStringLiteral("Customer desk"));
        const QString formName = r.compiled.form.name;
        // the form keeps its name across changes, so applying replaces it
        QCOMPARE(d.formName(), formName);
        // undo one step
        QVERIFY(d.undoLast());
        QVERIFY(d.currentSpec().value("title").toString() != QLatin1String("Customer desk"));
        // nonsense: no change, a helpful answer
        r = d.request("blorp zzz");
        QVERIFY(!r.ok);
        QVERIFY(!r.reply.isEmpty());
        checkValid(AppSpec::compile(d.currentSpec(), &m_db, m_project, d.formName()));
    }

    // The modern widgets by their everyday names (and typos), filled from the data, refined by chat, running.
    void plannerBuildsModernWidgets()
    {
        QCOMPARE(AppSpec::widgetTypeFor("chips"), QStringLiteral("Tags"));
        QCOMPARE(AppSpec::widgetTypeFor("stepper"), QStringLiteral("Steps"));
        QCOMPARE(AppSpec::widgetTypeFor("stars"), QStringLiteral("Rating"));
        QCOMPARE(AppSpec::widgetTypeFor("navbar"), QStringLiteral("AppBar"));
        QCOMPARE(AppSpec::widgetTypeFor("card"), QStringLiteral("KpiCard"));     // old meaning kept
        QCOMPARE(AppSpec::widgetTypeFor("spinner"), QStringLiteral("SpinBox"));
        QCOMPARE(AppSpec::widgetTypeFor("accordian"), QStringLiteral("Accordion"));
        QCOMPARE(AppSpec::widgetTypeFor("qr code"), QStringLiteral("QrCode"));
        QCOMPARE(AppSpec::widgetTypeFor("qr reader"), QStringLiteral("QrScanner"));

        AppDesigner d(&m_db);
        d.setProject(&m_project);
        d.setUseModel(false);
        DesignResult r = d.request("sales page with an app bar, tags by region, a card list and a progres ring");
        QVERIFY2(r.ok, qPrintable(r.reply));
        QHash<QString, const WidgetItem *> byType;
        foreach (const WidgetItem &w, r.compiled.form.widgets) byType.insert(w.type, &w);
        foreach (const QString &t, QStringList() << "AppBar" << "Tags" << "CardList" << "ProgressRing") QVERIFY2(byType.contains(t), qPrintable(t + ": " + names(r.compiled.form).join(", ")));
        QCOMPARE(byType.value("Tags")->props.value("itemsColumn").toString(), QStringLiteral("Region"));
        QVERIFY(byType.value("CardList")->props.value("bindQuery").toString().contains("GROUP BY"));
        QVERIFY(!byType.contains("Label") || byType.value("AppBar"));   // the app bar replaces the heading
        checkValid(r.compiled);

        r = d.request("also add a timline and a rating");
        QVERIFY2(r.ok, qPrintable(r.reply));
        bool timeline = false, rating = false, field = false;
        foreach (const WidgetItem &w, r.compiled.form.widgets) {
            if (w.type == "Timeline") timeline = !w.props.value("bindQuery").toString().isEmpty();
            if (w.type == "Rating") rating = true;
            if (w.type == "LineEdit" || w.type == "ComboBox") field = true;
        }
        QVERIFY(timeline && rating && !field);
        r = d.request("add a color qr code and a qr scanner");
        QVERIFY2(r.ok, qPrintable(r.reply));
        bool code = false, scanner = false;
        foreach (const WidgetItem &w, r.compiled.form.widgets) {
            if (w.type == "QrCode") code = w.props.value("colorMode").toString() == "color" && !w.props.value("bindColumn").toString().isEmpty();
            if (w.type == "QrScanner") scanner = true;
        }
        QVERIFY2(code && scanner, qPrintable(r.reply + names(r.compiled.form).join(", ")));
        checkValid(r.compiled);
        r = d.request("remove the tags");
        QVERIFY2(r.ok, qPrintable(r.reply));
        foreach (const WidgetItem &w, r.compiled.form.widgets) QVERIFY(w.type != "Tags");
        r = d.request("add tabs 'Open, Won, Lost' and a stepper");
        QVERIFY2(r.ok, qPrintable(r.reply));
        bool tabs = false, steps = false;
        foreach (const WidgetItem &w, r.compiled.form.widgets) {
            if (w.type == "TabBar") tabs = w.props.value("items").toStringList() == (QStringList() << "Open" << "Won" << "Lost");
            if (w.type == "Steps") steps = true;
        }
        QVERIFY(tabs && steps);
        checkValid(AppSpec::compile(d.currentSpec(), &m_db, m_project, d.formName()));

        // it runs: the bound widgets show data
        AppSpec::Compiled c = AppSpec::compile(d.currentSpec(), &m_db, m_project, d.formName());
        Project p = m_project;
        p.forms.prepend(c.form);
        p.startForm = c.form.name;
        ScriptModule m;
        m.name = AppSpec::moduleName(c.form.name);
        m.code = c.code;
        p.scripts << m;
        p.setDatabasePath(copyDb());
        AppRuntime rt(p);
        rt.setHeadless(true);
        QString err;
        QVERIFY2(rt.start(&err), qPrintable(err));
        rt.showForm(c.form.name);
        QVERIFY2(errors(rt).isEmpty(), qPrintable(errors(rt).join("\n")));
        foreach (const WidgetItem &w, c.form.widgets) {
            if (w.type == "CardList") QVERIFY(WidgetAdapter::items(rt.widget(w.name)).size() >= 2);
            if (w.type == "ProgressRing") QVERIFY(WidgetAdapter::value(rt.widget(w.name)).toDouble() > 0);
        }
    }

    void generatedCodeWorksInTheRuntime()
    {
        // the form runs: Save inserts a record, the required check stops empty input, Delete removes it
        QString dbPath = copyDb();
        Database db;
        QVERIFY(db.open(dbPath));
        QJsonObject spec = AppPlanner::plan("form to add customers with name, city and credit limit, name required, with a list and a delete button",
                                            QJsonObject(), &db, m_project, 0, 0);
        AppSpec::Compiled c = AppSpec::compile(spec, &db, m_project);
        checkValid(c);
        const qint64 before = db.rowCount("Customers");
        db.close();
        Project p = m_project;
        p.forms.prepend(c.form);
        p.startForm = c.form.name;
        ScriptModule m;
        m.name = AppSpec::moduleName(c.form.name);
        m.code = c.code;
        p.scripts << m;
        p.setDatabasePath(dbPath);
        AppRuntime rt(p);
        rt.setHeadless(true);
        QString err;
        QVERIFY2(rt.start(&err), qPrintable(err));
        rt.showForm(c.form.name);
        QVERIFY2(errors(rt).isEmpty(), qPrintable(errors(rt).join("\n")));
        QWidget *page = rt.form(c.form.name);
        QVERIFY(page);
        QLineEdit *name = page->findChild<QLineEdit *>("txtCustomer");
        QVERIFY(name);
        // empty name: nothing saved (the message box is suppressed in headless mode)
        rt.scripts()->dispatch("btnSave", "clicked", QVariantList());
        QCOMPARE(rt.database()->rowCount("Customers"), before);
        name->setText("Contoso");
        if (QSpinBox *s = page->findChild<QSpinBox *>("spnCreditLimit")) s->setValue(1234);
        rt.scripts()->dispatch("btnSave", "clicked", QVariantList());
        QCOMPARE(rt.database()->rowCount("Customers"), before + 1);
        QCOMPARE(rt.database()->scalar("SELECT Credit_Limit FROM Customers WHERE Customer = 'Contoso'").toInt(), 1234);
        QCOMPARE(name->text(), QString());   // boxes emptied after saving
        QVERIFY2(errors(rt).isEmpty(), qPrintable(errors(rt).join("\n")));
    }

    void codeConvertsToEveryLanguage()
    {
        QJsonObject spec = AppPlanner::plan("sales dashboard with total amount, a filter by region and a chart by region",
                                            QJsonObject(), &m_db, m_project, 0, 0);
        AppSpec::Compiled c = AppSpec::compile(spec, &m_db, m_project);
        checkValid(c);
        foreach (const QString &lang, QStringList() << "python" << "vba" << "csharp" << "java" << "cpp" << "r") {
            CodeConverter::Result r = CodeConverter::convert(c.code, "javascript", lang, names(c.form), AppSpec::moduleName(c.form.name));
            QVERIFY2(r.ok, qPrintable(lang + ": " + r.error));
            QVERIFY2(!AppSpec::specFromCode(r.code).isEmpty(), qPrintable(lang + ": spec comment lost"));
        }
    }

    void existingFormsCanBeChanged()
    {
        // a hand-made form: every widget keeps its place, new parts go below
        const FormModel *dash = m_project.form("Dashboard");
        QVERIFY(dash);
        QJsonObject spec = AppSpec::fromForm(*dash);
        AppSpec::Compiled same = AppSpec::compile(spec, &m_db, m_project, "Dashboard");
        QVERIFY(same.ok);
        QCOMPARE(same.form.name, QStringLiteral("Dashboard"));
        QCOMPARE(same.form.widgets.size(), dash->widgets.size());
        foreach (const WidgetItem &w, dash->widgets) {
            const WidgetItem *n = widget(same.form, w.name);
            QVERIFY2(n, qPrintable(w.name));
            QCOMPARE(n->geometry, w.geometry);
            QCOMPARE(n->type, w.type);
        }
        QString reply;
        QJsonObject more = AppPlanner::plan("add a pie chart of amount by category", spec, &m_db, m_project, &reply, 0);
        AppSpec::Compiled c = AppSpec::compile(more, &m_db, m_project, "Dashboard");
        QVERIFY(c.ok);
        QCOMPARE(c.form.widgets.size(), dash->widgets.size() + 1);
        int bottom = 0;
        foreach (const WidgetItem &w, dash->widgets) bottom = qMax(bottom, w.geometry.bottom());
        QVERIFY(c.form.widgets.last().geometry.top() > bottom);
    }

    void missingPartsAreFilledIn()
    {
        // a small model answered "add customers" with a list and a card, but no boxes and no chart
        QJsonObject model;
        model["title"] = "Customers";
        model["mode"] = "view";
        model["items"] = QJsonArray() << QJsonObject{{"kind", "heading"}, {"text", "Customers"}} << QJsonObject{{"kind", "grid"}}
                                      << QJsonObject{{"kind", "button"}, {"action", "save"}};
        QJsonObject draft = AppPlanner::plan("form to add customers with name and city, and a chart by segment", QJsonObject(), &m_db, m_project, 0, 0);
        QStringList added = AppDesigner::complete(model, draft);
        QVERIFY2(!added.isEmpty(), "nothing added");
        AppSpec::Compiled c = AppSpec::compile(model, &m_db, m_project);
        checkValid(c);
        QStringList types;
        foreach (const WidgetItem &w, c.form.widgets) types << w.type;
        QVERIFY2(types.contains("LineEdit") && types.contains("Chart"), qPrintable(types.join(",")));
        QCOMPARE(c.spec.value("mode").toString(), QStringLiteral("add"));
        QVERIFY(c.code.contains("db.insert(\"Customers\""));
        // a chart without a group column is grouped by a sensible column, a Save button without boxes is left out
        QJsonObject spec;
        spec["table"] = "Sales";
        spec["items"] = QJsonArray() << QJsonObject{{"kind", "chart"}, {"valueColumn", "Amount"}, {"title", "Amount by Region"}}
                                     << QJsonObject{{"kind", "button"}, {"action", "save"}, {"text", "Save"}};
        c = AppSpec::compile(spec, &m_db, m_project);
        checkValid(c);
        QCOMPARE(c.form.widgets.size(), 1);
        QVERIFY(c.form.widgets.first().props.value("bindQuery").toString().contains("\"Region\""));
        // "make the chart a pie": the model sent the form back unchanged, the asked change is still made
        QJsonObject previous;
        previous["table"] = "Sales";
        previous["items"] = QJsonArray() << QJsonObject{{"kind", "chart"}, {"chartType", "bar"}, {"labelColumn", "Region"}, {"valueColumn", "Amount"}}
                                         << QJsonObject{{"kind", "button"}, {"action", "save"}, {"text", "Save"}};
        QJsonObject changed = AppPlanner::plan("make the chart a pie chart", previous, &m_db, m_project, 0, 0);
        QJsonObject answer = previous;
        QJsonArray answerItems = answer["items"].toArray();
        answerItems[1] = QJsonObject{{"kind", "button"}, {"text", "Save"}};
        answer["items"] = answerItems;
        added = AppDesigner::complete(answer, changed, previous);
        QCOMPARE(answer["items"].toArray().at(0).toObject().value("chartType").toString(), QStringLiteral("pie"));
        QVERIFY2(!added.join(" ").contains("save", Qt::CaseInsensitive), qPrintable(added.join(" | ")));
    }

    void modelPathWithMockServer()
    {
#ifdef SGAB_NO_LLM
        QSKIP("the no-LLM edition has no language model (its engine is tested in no-llm-edition/tests)");
#endif
        QString python = QStandardPaths::findExecutable("python3");
        if (python.isEmpty()) python = QStandardPaths::findExecutable("python");
        if (python.isEmpty()) QSKIP("no Python for the mock AI server");
        QString model = m_tmp.filePath("mock-model-Q4_K_M.gguf");
        { QFile f(model); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("GGUF"); }
        const QString log = m_tmp.filePath("mock.log");
        qputenv("MOCK_DESIGNER_LOG", log.toLocal8Bit());
        AiSetup s;
        s.serverProgram = QStringLiteral(SGAB_TEST_DATA "/mock_designer_server.py");
        s.serverPrefixArgs << "--mock";
        s.model = AiSetup::modelInfo(model);
        s.support = AiSetup::Ready;
        AiEngine engine;
        QString err;
        if (!engine.ensureStarted(s, &err, 30000)) {
#ifdef Q_OS_WIN
            QSKIP(qPrintable("mock AI server did not start: " + err));
#else
            QFAIL(qPrintable(err));
#endif
        }
        AppDesigner d(&m_db);
        d.setProject(&m_project);
        d.setSetup(s);
        d.setEngine(&engine);
        QVERIFY(d.modelAvailable());

        DesignResult r = d.request("a form for new custmers please");
        QVERIFY2(r.ok, qPrintable(r.reply + r.note));
        QCOMPARE(r.engine, QStringLiteral("ai"));
        QCOMPARE(r.reply, QStringLiteral("I made a form to add customers, with a list and a button that counts them."));
        checkValid(r.compiled);
        QVERIFY(r.compiled.code.contains("btnHowMany_clicked"));
        QVERIFY(r.compiled.code.contains("db.insert(\"Customers\""));
        // the request carried the schema (grammar), the data catalog and the spelling hint
        QFile lf(log);
        QVERIFY(lf.open(QIODevice::ReadOnly));
        QJsonObject req = QJsonDocument::fromJson(lf.readAll().split('\n').first()).object();
        QCOMPARE(req.value("response_format").toObject().value("type").toString(), QStringLiteral("json_schema"));
        QString all = QString::fromUtf8(QJsonDocument(req.value("messages").toArray()).toJson());
        QVERIFY(all.contains("Credit_Limit"));
        QVERIFY2(all.contains("Customers"), "catalog missing");
        QVERIFY2(all.contains("first draft"), "the planner's draft is not given to the model");
        lf.close();

        // a broken first answer: the designer asks again and succeeds
        d.start();
        r = d.request("BROKEN please make a customer form");
        QVERIFY2(r.ok, qPrintable(r.note));
        QCOMPARE(r.engine, QStringLiteral("ai"));

        // an answer full of wrong names is repaired, never applied broken
        d.start();
        r = d.request("TYPOS sales overview");
        QVERIFY(r.ok);
        checkValid(r.compiled);
        QVERIFY(!r.compiled.code.contains("oops"));
        engine.stop();

        // engine gone: the built-in designer answers instead, and says why
        AiSetup gone = s;
        gone.serverProgram = m_tmp.filePath("missing-llama-server");
        gone.serverPrefixArgs.clear();
        AiEngine dead;
        d.setSetup(gone);
        d.setEngine(&dead);
        d.start();
        r = d.request("form to add customers");
        QVERIFY(r.ok);
        QCOMPARE(r.engine, QStringLiteral("builtin"));
        QVERIFY(!r.note.isEmpty());
    }

    void specializedDesignerModel()
    {
#ifdef SGAB_NO_LLM
        QSKIP("the no-LLM edition has no language model");
#endif
        // the schema of the designer model keeps its key order, and canonical() writes specs in that order
        QJsonParseError pe;
        QJsonDocument sd = QJsonDocument::fromJson(AppSpec::designerSchema(), &pe);
        QVERIFY2(sd.isObject(), qPrintable(pe.errorString()));
        const QByteArray schema = AppSpec::designerSchema();
        QVERIFY(schema.indexOf("\"title\"") < schema.indexOf("\"table\"") && schema.indexOf("\"table\"") < schema.indexOf("\"mode\"")
                && schema.indexOf("\"mode\"") < schema.indexOf("\"items\"") && schema.indexOf("\"items\"") < schema.indexOf("\"message\""));
        QVERIFY(schema.contains("\"assistant\"") && schema.contains("\"login\""));   // kinds the general schema leaves out
        QJsonObject spec = AppSpec::parse("{\"message\":\"m\",\"items\":[{\"required\":true,\"column\":\"City\",\"kind\":\"field\",\"x\":5},"
                                          "{\"kind\":\"grid\",\"name\":\"gridCustomers\",\"target\":\"t\"}],\"mode\":\"add\",\"table\":\"Customers\","
                                          "\"title\":\"New customer\",\"formName\":\"NewCustomer\"}");
        QCOMPARE(AppSpec::canonical(spec), QStringLiteral("{\"title\":\"New customer\",\"table\":\"Customers\",\"mode\":\"add\",\"items\":["
                                                          "{\"kind\":\"field\",\"column\":\"City\",\"required\":true},"
                                                          "{\"kind\":\"grid\",\"name\":\"gridCustomers\"}],\"message\":\"m\"}"));
        QCOMPARE(AppSpec::parse(AppSpec::canonical(spec)).value("items").toArray().size(), 2);

        // a model file named sgab-designer-* is the designer model: the designer uses it with the short prompt
        QString python = QStandardPaths::findExecutable("python3");
        if (python.isEmpty()) python = QStandardPaths::findExecutable("python");
        if (python.isEmpty()) QSKIP("no Python for the mock AI server");
        QString general = m_tmp.filePath("general-model-Q4_K_M.gguf");
        QString special = m_tmp.filePath("sgab-designer-Qwen3-0.6B-Q8_0.gguf");
        foreach (const QString &f, QStringList() << general << special) { QFile x(f); QVERIFY(x.open(QIODevice::WriteOnly)); x.write("GGUF"); }
        const QString log = m_tmp.filePath("mock-special.log");
        qputenv("MOCK_DESIGNER_LOG", log.toLocal8Bit());
        AiSetup s;
        s.hw.totalRamMB = 8192;
        s.hw.cores = 4;
        s.hw.avx2 = true;
        s.serverProgram = QStringLiteral(SGAB_TEST_DATA "/mock_designer_server.py");
        s.serverPrefixArgs << "--mock";
        s.model = AiSetup::modelInfo(general);
        s.designerModel = AiSetup::modelInfo(special);
        QCOMPARE(s.designerModel.role, QStringLiteral("designer"));
        s.support = AiSetup::Ready;
        AiEngine engine;
        AppDesigner d(&m_db);
        d.setProject(&m_project);
        d.setSetup(s);
        d.setEngine(&engine);
        QVERIFY(d.modelAvailable());
        QVERIFY(d.specializedPrompts());
        DesignResult r = d.request("a form for new custmers please");
        QVERIFY2(r.ok, qPrintable(r.reply + r.note));
        QCOMPARE(r.engine, QStringLiteral("ai"));
        checkValid(r.compiled);
        QCOMPARE(QFileInfo(engine.modelPath()).fileName(), QFileInfo(special).fileName());
        QFile lf(log);
        QVERIFY(lf.open(QIODevice::ReadOnly));
        QJsonObject req = QJsonDocument::fromJson(lf.readAll().split('\n').first()).object();
        QJsonArray msgs = req.value("messages").toArray();
        QVERIFY(msgs.at(0).toObject().value("content").toString().startsWith("SGAB designer: form spec."));
        QVERIFY(msgs.at(0).toObject().value("content").toString().contains("Credit_Limit"));          // the data catalog
        QVERIFY(msgs.at(1).toObject().value("content").toString().startsWith("Design a new form: "));
        QVERIFY(!msgs.at(1).toObject().value("content").toString().contains("first draft"));         // no draft, no long guide
        QVERIFY(req.value("response_format").toObject().value("json_schema").toObject().value("schema").toObject().value("properties").toObject().contains("items"));
        lf.close();
        // a change is asked with the form as it is now, in the canonical form
        r = d.request("make city required");
        QVERIFY(r.ok);
        QVERIFY(lf.open(QIODevice::ReadOnly));
        QList<QByteArray> lines = lf.readAll().split('\n');
        lines.removeAll(QByteArray());
        QJsonObject req2 = QJsonDocument::fromJson(lines.last()).object();
        QVERIFY(req2.value("messages").toArray().at(1).toObject().value("content").toString().startsWith("The form now:\n{\"title\":"));
        engine.stop();
        // turned off in the AI settings: the general model and its prompt
        AiSetup::setSpecializedEnabled(false);
        QVERIFY(!d.specializedPrompts());
        AiSetup::setSpecializedEnabled(true);
    }

    void designerWindowPreviewApplyUndo()
    {
        QString dir = m_tmp.filePath("proj");
        QDir().mkpath(dir);
        QFile::copy(examples() + "/sales_manager.sgab", dir + "/sales_manager.sgab");
        QFile::copy(examples() + "/sales_manager.db", dir + "/sales_manager.db");
        QFile::setPermissions(dir + "/sales_manager.db", QFile::ReadOwner | QFile::WriteOwner);
        MainWindow w;
        w.show();
        QVERIFY(w.openProject(dir + "/sales_manager.sgab"));
        const int forms = w.project().forms.size();
        const int modules = w.project().scripts.size();
        const qint64 customers = w.database()->rowCount("Customers");
        AiDesignerDialog *d = w.aiDesigner();
        d->show();
        d->startFor(QString());
        QVERIFY(d->send("form to add new custmers with name and city, and a list of them"));
        QVERIFY(d->previewCanvas());
        QVERIFY(d->previewCanvas()->form()->widgets.size() >= 5);
        // nothing changed in the project yet
        QCOMPARE(w.project().forms.size(), forms);

        // try it: runs on a copy of the data
        RuntimeWindow *rw = d->tryIt();
        QVERIFY(rw);
        QLineEdit *e = rw->findChild<QLineEdit *>("txtCustomer");
        QVERIFY(e);
        e->setText("Only in the copy");
        QAbstractButton *save = rw->findChild<QAbstractButton *>("btnSave");
        QVERIFY(save);
        save->click();
        QCOMPARE(rw->runtime()->database()->rowCount("Customers"), customers + 1);
        rw->close();
        QCOMPARE(w.database()->rowCount("Customers"), customers);   // the real data is untouched

        // apply in VBA, then undo
        d->setCodeLanguage("vba");
        QVERIFY(d->apply());
        QCOMPARE(w.project().forms.size(), forms + 1);
        QCOMPARE(w.project().scripts.size(), modules + 1);
        const ScriptModule &m = w.project().scripts.last();
        QCOMPARE(m.language, QStringLiteral("vba"));
        QVERIFY(m.name.startsWith("AI_"));
        QVERIFY(w.canvas(w.project().forms.last().name));
        QVERIFY(w.checkScripts());
        // a change by chat now replaces the same form
        QVERIFY(d->send("add a delete button"));
        QVERIFY(d->apply());
        QCOMPARE(w.project().forms.size(), forms + 1);
        QCOMPARE(w.project().scripts.size(), modules + 1);
        QVERIFY(w.project().scripts.last().code.contains("db.Remove") || w.project().scripts.last().code.contains("db.remove"));
        QVERIFY(w.undoAiDesign());
        QVERIFY(w.undoAiDesign());
        QCOMPARE(w.project().forms.size(), forms);
        QCOMPARE(w.project().scripts.size(), modules);
        QVERIFY(!w.undoAiDesign());

        // reopening the designer on an AI-made form continues from its spec
        d->startFor(QString());
        QVERIFY(d->send("sales dashboard with a chart by region"));
        QVERIFY(d->apply());
        const QString made = w.project().forms.last().name;
        d->startFor(made);
        QCOMPARE(d->designer()->currentSpec().value("formName").toString(), made);
        QVERIFY(d->send("make the chart a pie"));
        bool pie = false;
        foreach (const WidgetItem &it, d->result().compiled.form.widgets) if (it.type == "Chart" && it.props.value("chartType") == "pie") pie = true;
        QVERIFY(pie);
        w.discardChanges();
        d->close();
    }
};

QTEST_MAIN(TestAiDesigner)
#include "test_aidesigner.moc"
