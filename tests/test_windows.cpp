// Apps with several windows: pages, windows, pop-up dialogs, the history of the pages and the shared
// navigation, in every script language. The dialogs are real ones (not headless): a timer plays the person.
#include <QtTest>
#include <QAction>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QTabBar>
#include <QTemporaryDir>
#include <QToolButton>

#include <functional>

#include "auth.h"
#include "formcode.h"
#include "navbar.h"
#include "project.h"
#include "pythonbridge.h"
#include "runtime.h"
#include "scripthost.h"
#include "transpiler.h"

static WidgetItem item(const QString &type, const QString &name, const QRect &geo, const QVariantMap &props = QVariantMap())
{
    WidgetItem w;
    w.id = Project::newId();
    w.type = type;
    w.name = name;
    w.geometry = geo;
    w.props = props;
    return w;
}

static QVariantMap action(const QString &what, const QString &arg = QString())
{
    QVariantMap m;
    m["action"] = what;
    m["actionArg"] = arg;
    return m;
}

static FormModel formOf(const QString &name, const QString &opensAs)
{
    FormModel f;
    f.name = f.title = name;
    f.opensAs = opensAs;
    f.width = 400;
    f.height = 260;
    return f;
}

// Main and Orders are pages, NameDialog and Ask are dialogs, Notes is a window.
static Project sample()
{
    Project p;
    p.name = "Windows";
    FormModel main = formOf("Main", "page");
    main.widgets << item("Button", "btnOpen", QRect(10, 10, 100, 30)) << item("Label", "lblOut", QRect(10, 50, 300, 24))
                 << item("Button", "btnDirect", QRect(120, 10, 100, 30), action("showForm", "NameDialog"))
                 << item("Button", "btnNotes", QRect(230, 10, 100, 30), action("showForm", "Notes"))
                 << item("Button", "btnBack", QRect(10, 90, 100, 30), action("back"))
                 << item("Button", "btnForward", QRect(120, 90, 100, 30), action("forward"));
    FormModel orders = formOf("Orders", "page");
    orders.icon = "cart";
    orders.menuGroup = "Sales";
    FormModel dlg = formOf("NameDialog", "dialog");
    dlg.widgets << item("LineEdit", "txtName", QRect(10, 10, 200, 26)) << item("Button", "btnOK", QRect(10, 50, 100, 30), action("closeForm", "ok"))
                << item("Button", "btnCancel", QRect(120, 50, 100, 30), action("closeForm")) << item("Button", "btnMore", QRect(230, 50, 100, 30), action("showForm", "Ask"));
    dlg.acceptButton = "btnOK";
    dlg.cancelButton = "btnCancel";
    FormModel ask = formOf("Ask", "dialog");
    ask.resizable = false;
    ask.widgets << item("Button", "btnYes", QRect(10, 10, 100, 30), action("closeForm", "yes"));
    FormModel notes = formOf("Notes", "window");
    notes.widgets << item("LineEdit", "txtNote", QRect(10, 10, 200, 26)) << item("Button", "btnDone", QRect(10, 50, 100, 30), action("closeForm", "done"));
    p.forms << main << orders << dlg << ask << notes;
    p.startForm = "Main";
    return p;
}

class TestWindows : public QObject {
    Q_OBJECT
    QTemporaryDir m_tmp;
    int m_n = 0;

    AppRuntime *run(Project p, const QString &language = QString(), const QString &code = QString(), bool headless = false)
    {
        if (!code.isEmpty()) {
            ScriptModule m;
            m.name = "Module1";
            m.language = language;
            m.code = code;
            p.scripts << m;
        }
        AppRuntime *rt = new AppRuntime(p);
        rt->setHeadless(headless);
        QString err;
        if (!rt->start(&err, m_tmp.filePath(QString("w%1.db").arg(++m_n)))) qWarning("start failed: %s", qPrintable(err));
        return rt;
    }
    static QStringList errors(AppRuntime *rt)
    {
        QStringList l;
        foreach (const QString &line, rt->outputLog()) if (line.contains("rror") || line.contains("Cannot") || line.contains("not ")) l << line;
        return l;
    }
    // Runs the step as soon as the form is open (from the event loop of whoever waits).
    static void whenOpen(AppRuntime *rt, const QString &form, const std::function<void()> &step)
    {
        QTimer *t = new QTimer(rt);
        t->setInterval(10);
        connect(t, &QTimer::timeout, rt, [=]() {
            if (!rt->isFormOpen(form) || !rt->formWindow(form)->isVisible()) return;
            t->stop();
            t->deleteLater();
            step();
        });
        t->start();
    }
    static void press(AppRuntime *rt, const char *button) { qobject_cast<QAbstractButton *>(rt->widget(button))->click(); }
    static void type(AppRuntime *rt, const char *edit, const QString &text) { qobject_cast<QLineEdit *>(rt->widget(edit))->setText(text); }
    static QString text(AppRuntime *rt, const char *label) { return qobject_cast<QLabel *>(rt->widget(label))->text(); }

private slots:
    // The same dialog in every language: opened with a value, kept open while the name is empty, then its result.
    void dialogInEveryLanguage_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("code");
        QTest::newRow("javascript") << "javascript" <<
            "function btnOpen_clicked() {\n    var r = app.openDialog('NameDialog', 'Ann');\n    if (r === 'ok') lblOut.text = 'Hello ' + txtName.text;\n    else lblOut.text = 'cancelled';\n}\n"
            "function NameDialog_opened(data) { txtName.text = data; }\n"
            "function btnOK_clicked() { if (txtName.text === '') { app.keepOpen(); print('name missing'); } }\n"
            "function NameDialog_closed(result) { print('closed ' + (result ? result : 'without')); }\n";
        QTest::newRow("python") << "python" <<
            "def btnOpen_clicked():\n    r = app.openDialog('NameDialog', 'Ann')\n    if r == 'ok':\n        lblOut.text = 'Hello ' + txtName.text\n    else:\n        lblOut.text = 'cancelled'\n\n"
            "def NameDialog_opened(data):\n    txtName.text = data\n\n"
            "def btnOK_clicked():\n    if txtName.text == '':\n        app.keepOpen()\n        print('name missing')\n\n"
            "def NameDialog_closed(result):\n    print('closed ' + (result or 'without'))\n";
        QTest::newRow("vba") << "vba" <<
            "Sub btnOpen_Click()\n    Dim r\n    r = app.OpenDialog(\"NameDialog\", \"Ann\")\n    If r = \"ok\" Then\n        lblOut.Text = \"Hello \" & txtName.Text\n    Else\n        lblOut.Text = \"cancelled\"\n    End If\nEnd Sub\n"
            "Sub NameDialog_Opened(ByVal data)\n    txtName.Text = data\nEnd Sub\n"
            "Sub btnOK_Click()\n    If txtName.Text = \"\" Then\n        app.KeepOpen\n        Debug.Print \"name missing\"\n    End If\nEnd Sub\n"
            "Sub NameDialog_Closed(ByVal result)\n    If result = \"ok\" Then\n        Debug.Print \"closed ok\"\n    Else\n        Debug.Print \"closed without\"\n    End If\nEnd Sub\n";
        QTest::newRow("csharp") << "csharp" <<
            "void btnOpen_Click()\n{\n    var r = app.OpenDialog(\"NameDialog\", \"Ann\");\n    if (r == \"ok\") lblOut.Text = \"Hello \" + txtName.Text;\n    else lblOut.Text = \"cancelled\";\n}\n"
            "void NameDialog_Opened(object data)\n{\n    txtName.Text = data;\n}\n"
            "void btnOK_Click()\n{\n    if (txtName.Text == \"\") { app.KeepOpen(); Console.WriteLine(\"name missing\"); }\n}\n"
            "void NameDialog_Closed(object result)\n{\n    Console.WriteLine(\"closed \" + (result == null ? \"without\" : result));\n}\n";
        QTest::newRow("java") << "java" <<
            "void btnOpen_clicked() {\n    Object r = app.openDialog(\"NameDialog\", \"Ann\");\n    if (\"ok\".equals(r)) lblOut.setText(\"Hello \" + txtName.getText());\n    else lblOut.setText(\"cancelled\");\n}\n"
            "void NameDialog_opened(Object data) {\n    txtName.setText(data);\n}\n"
            "void btnOK_clicked() {\n    if (txtName.getText().isEmpty()) { app.keepOpen(); System.out.println(\"name missing\"); }\n}\n"
            "void NameDialog_closed(Object result) {\n    System.out.println(\"closed \" + (result == null ? \"without\" : result));\n}\n";
        QTest::newRow("cpp") << "cpp" <<
            "void btnOpen_clicked() {\n    auto r = app.openDialog(\"NameDialog\", \"Ann\");\n    if (r == \"ok\") lblOut.text = \"Hello \" + txtName.text;\n    else lblOut.text = \"cancelled\";\n}\n"
            "void NameDialog_opened(auto data) {\n    txtName.text = data;\n}\n"
            "void btnOK_clicked() {\n    if (txtName.text == \"\") { app.keepOpen(); std::cout << \"name missing\" << std::endl; }\n}\n"
            "void NameDialog_closed(auto result) {\n    if (result == \"ok\") std::cout << \"closed ok\" << std::endl;\n    else std::cout << \"closed without\" << std::endl;\n}\n";
        QTest::newRow("r") << "r" <<
            "btnOpen_clicked <- function() {\n    r <- app$openDialog(\"NameDialog\", \"Ann\")\n    if (identical(r, \"ok\")) {\n        lblOut$text <- paste(\"Hello\", txtName$text)\n    } else {\n        lblOut$text <- \"cancelled\"\n    }\n}\n"
            "NameDialog_opened <- function(data) {\n    txtName$text <- data\n}\n"
            "btnOK_clicked <- function() {\n    if (txtName$text == \"\") {\n        app$keepOpen()\n        cat(\"name missing\\n\")\n    }\n}\n"
            "NameDialog_closed <- function(result) {\n    if (is.null(result)) cat(\"closed without\\n\") else cat(\"closed ok\\n\")\n}\n";
    }
    void dialogInEveryLanguage()
    {
        QFETCH(QString, language);
        QFETCH(QString, code);
        if (language == "python" && !PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        AppRuntime *r = run(sample(), language, code);      // the window owns it
        RuntimeWindow w(r);
        w.show();
        QString first;
        bool modal = false, stayed = false;
        whenOpen(r, "NameDialog", [&]() {
            QTRY_COMPARE(qobject_cast<QLineEdit *>(r->widget("txtName"))->text(), QString("Ann"));
            first = "Ann";
            modal = r->formWindow("NameDialog")->isModal();
            type(r, "txtName", "");
            press(r, "btnOK");                 // refused
            stayed = r->isFormOpen("NameDialog");
            type(r, "txtName", "Bob");
            press(r, "btnOK");
        });
        press(r, "btnOpen");
        QTRY_COMPARE_WITH_TIMEOUT(text(r, "lblOut"), QString("Hello Bob"), 20000);
        QCOMPARE(first, QString("Ann"));
        QVERIFY(modal);
        QVERIFY(stayed);
        QVERIFY(!r->isFormOpen("NameDialog"));
        QTRY_VERIFY(r->outputLog().join("\n").contains("closed ok"));
        QVERIFY(r->outputLog().join("\n").contains("name missing"));
        // Esc presses the Cancel button: nothing comes back
        whenOpen(r, "NameDialog", [&]() { QTest::keyClick(r->formWindow("NameDialog"), Qt::Key_Escape); });
        press(r, "btnOpen");
        QTRY_COMPARE_WITH_TIMEOUT(text(r, "lblOut"), QString("cancelled"), 20000);
        QTRY_VERIFY(r->outputLog().join("\n").contains("closed without"));
        QVERIFY2(errors(r).isEmpty(), qPrintable(errors(r).join("\n")));
    }

    // Windows, the history and forms as objects, in every language.
    void windowsAndHistoryInEveryLanguage_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("code");
        const QString js = "app.openWindow('Notes', 7);\nif (app.isOpen('Notes')) print('open ' + app.openForms().length);\nNotes.title = 'My notes';\nNotes.close('bye');\n"
                           "app.showForm('Orders', 5);\nprint('page ' + app.currentForm());\napp.goBack();\nprint('page ' + app.currentForm());\nif (app.canGoForward()) app.goForward();\nMain.show();\nprint('page ' + app.currentForm());\n";
        QString pascal = js;
        foreach (const char *n, QList<const char *>() << "openWindow" << "isOpen" << "openForms" << "showForm" << "currentForm" << "goBack" << "canGoForward" << "goForward")
            pascal.replace(QString(".") + n, QString(".") + QChar(n[0]).toUpper() + (n + 1));
        pascal.replace("'", "\"").replace(".title", ".Text").replace(".close(", ".Close(").replace(".show()", ".Show()").replace(".length", ".Count").replace("print(", "Console.WriteLine(");
        QString java = js;
        java.replace("'", "\"").replace(".length", ".size()").replace("Notes.title = \"My notes\"", "Notes.setTitle(\"My notes\")").replace("print(", "System.out.println(");
        QString cpp = js;
        cpp.replace("'", "\"").replace(".length", ".size()").replace("print(\"open \" + app.openForms().size())", "std::cout << \"open \" << app.openForms().size() << std::endl")
            .replace("print(\"page \" + app.currentForm())", "std::cout << \"page \" << app.currentForm() << std::endl");
        QTest::newRow("javascript") << "javascript" << "function btnOpen_clicked() {\n" + js + "}\nfunction Orders_opened(n) { print('orders ' + n); }\n";
        QTest::newRow("csharp") << "csharp" << "void btnOpen_Click()\n{\n" + pascal + "}\nvoid Orders_Opened(object n) { Console.WriteLine(\"orders \" + n); }\n";
        QTest::newRow("java") << "java" << "void btnOpen_clicked() {\n" + java + "}\nvoid Orders_opened(Object n) { System.out.println(\"orders \" + n); }\n";
        QTest::newRow("cpp") << "cpp" << "void btnOpen_clicked() {\n" + cpp + "}\nvoid Orders_opened(auto n) { std::cout << \"orders \" << n << std::endl; }\n";
        QTest::newRow("python") << "python" <<
            "def btnOpen_clicked():\n    app.openWindow('Notes', 7)\n    if app.isOpen('Notes'):\n        print('open', len(app.openForms()))\n    Notes.title = 'My notes'\n    Notes.close('bye')\n"
            "    app.showForm('Orders', 5)\n    print('page', app.currentForm())\n    app.goBack()\n    print('page', app.currentForm())\n    if app.canGoForward():\n        app.goForward()\n    Main.show()\n    print('page', app.currentForm())\n\n"
            "def Orders_opened(n):\n    print('orders', n)\n";
        QTest::newRow("vba") << "vba" <<
            "Sub btnOpen_Click()\n    app.OpenWindow \"Notes\", 7\n    If app.IsOpen(\"Notes\") Then Debug.Print \"open \" & app.OpenForms().Count\n    Notes.Caption = \"My notes\"\n    Notes.Close \"bye\"\n"
            "    app.ShowForm \"Orders\", 5\n    Debug.Print \"page \" & app.CurrentForm()\n    app.GoBack\n    Debug.Print \"page \" & app.CurrentForm()\n    If app.CanGoForward() Then app.GoForward\n    Main.Show\n    Debug.Print \"page \" & app.CurrentForm()\nEnd Sub\n"
            "Sub Orders_Opened(ByVal n)\n    Debug.Print \"orders \" & n\nEnd Sub\n";
        QTest::newRow("r") << "r" <<
            "btnOpen_clicked <- function() {\n    app$openWindow(\"Notes\", 7)\n    if (app$isOpen(\"Notes\")) cat(\"open\", length(app$openForms()), \"\\n\")\n    Notes$title <- \"My notes\"\n    Notes$close(\"bye\")\n"
            "    app$showForm(\"Orders\", 5)\n    cat(\"page\", app$currentForm(), \"\\n\")\n    app$goBack()\n    cat(\"page\", app$currentForm(), \"\\n\")\n    if (app$canGoForward()) app$goForward()\n    Main$show()\n    cat(\"page\", app$currentForm(), \"\\n\")\n}\n"
            "Orders_opened <- function(n) {\n    cat(\"orders\", n, \"\\n\")\n}\n";
    }
    void windowsAndHistoryInEveryLanguage()
    {
        QFETCH(QString, language);
        QFETCH(QString, code);
        if (language == "python" && !PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        AppRuntime *r = run(sample(), language, code);      // the window owns it
        RuntimeWindow w(r);
        w.show();
        press(r, "btnOpen");
        r->scripts()->waitForPython(20000);
        QTRY_VERIFY2_WITH_TIMEOUT(r->outputLog().join("\n").count("orders 5") == 2, qPrintable(r->outputLog().join("\n")), 20000);
        QStringList said;
        foreach (const QString &l, r->outputLog()) if (l.contains("page ") || l.contains("open ")) said << l.mid(qMax(l.lastIndexOf("page "), l.lastIndexOf("open "))).trimmed();
        QCOMPARE(said.join("|"), QString("open 1|page Orders|page Main|page Main"));
        QCOMPARE(r->formTitle("Notes"), QString("My notes"));
        QVERIFY(!r->isFormOpen("Notes"));
        QCOMPARE(r->currentForm(), QString("Main"));
        QVERIFY2(errors(r).isEmpty(), qPrintable(errors(r).join("\n")));
    }

    void everythingFromButtonsWithoutCode()
    {
        AppRuntime *r = run(sample());      // the window owns it
        RuntimeWindow w(r);
        w.show();
        // a dialog on a dialog; each one closes with its own button
        QStringList seen;
        whenOpen(r, "NameDialog", [&]() {
            whenOpen(r, "Ask", [&]() { seen = r->openForms(); press(r, "btnYes"); });
            press(r, "btnMore");
            seen << QString::number(r->openForms().size());
            QTest::keyClick(r->formWindow("NameDialog"), Qt::Key_Return);      // Enter = OK
        });
        press(r, "btnDirect");
        QCOMPARE(seen, QStringList() << "NameDialog" << "Ask" << "1");
        QVERIFY(r->openForms().isEmpty());
        // a window stays next to the main window, and opens only once
        press(r, "btnNotes");
        QVERIFY(r->isFormOpen("Notes") && r->formWindow("Notes")->isVisible() && !r->formWindow("Notes")->isModal());
        press(r, "btnNotes");
        QCOMPARE(r->openForms(), QStringList() << "Notes");
        type(r, "txtNote", "kept");
        press(r, "btnDone");
        QVERIFY(!r->isFormOpen("Notes"));
        press(r, "btnNotes");
        QCOMPARE(qobject_cast<QLineEdit *>(r->widget("txtNote"))->text(), QString("kept"));      // the same window again
        r->formWindow("Notes")->close();       // the X
        QVERIFY(!r->isFormOpen("Notes"));
        // back and forward
        r->showForm("Orders");
        QVERIFY(r->canGo(-1) && !r->canGo(1));
        press(r, "btnBack");
        QCOMPARE(r->currentForm(), QString("Main"));
        QCOMPARE(r->historyTitle(1), QString("Orders"));
        press(r, "btnForward");
        QCOMPARE(r->currentForm(), QString("Orders"));
        QVERIFY2(errors(r).isEmpty(), qPrintable(errors(r).join("\n")));
    }

    void closingHandlerMayKeepAWindowOpen()
    {
        AppRuntime *r = run(sample(), "javascript",
            "function Notes_closing() { if (txtNote.text !== 'saved') app.keepOpen(); }\nfunction Notes_FormClosed(r) { print('gone'); }\n");      // the window owns it
        RuntimeWindow w(r);
        w.setAttribute(Qt::WA_DeleteOnClose, false);
        w.show();
        r->openWindow("Notes");
        r->formWindow("Notes")->close();
        QVERIFY(r->isFormOpen("Notes"));
        w.close();                             // the main window asks its windows first
        QVERIFY(w.isVisible() && r->isFormOpen("Notes"));
        type(r, "txtNote", "saved");
        r->formWindow("Notes")->close();
        QVERIFY(!r->isFormOpen("Notes"));
        QVERIFY(r->outputLog().join("\n").contains("gone"));
        w.close();
        QVERIFY(!w.isVisible());
    }

    void quitWhileADialogIsOpen()
    {
        AppRuntime *r = run(sample(), "javascript", "function btnOpen_clicked() { app.openDialog('NameDialog'); print('after'); }\nfunction btnMore_clicked() { app.quit(); }\n");
        QSignalSpy quit(r, SIGNAL(quitRequested()));
        QPointer<RuntimeWindow> w(new RuntimeWindow(r));     // deletes itself and the app when it closes
        w->show();
        QStringList log;
        connect(r, &AppRuntime::output, [&log](const QString &t) { log << t; });
        whenOpen(r, "NameDialog", [&]() { r->scripts()->callFunction("btnMore_clicked"); });
        press(r, "btnOpen");
        QTRY_COMPARE(quit.count(), 1);
        QVERIFY(log.join("\n").contains("after"));          // the handler ended in peace
        QTRY_VERIFY(w.isNull());
    }

    void mistakesAreExplained()
    {
        QScopedPointer<AppRuntime> rt(run(sample(), QString(), QString(), true));
        AppRuntime *r = rt.data();
        QVERIFY(!r->openDialog("Orders").isValid());
        QVERIFY(r->outputLog().last().contains("opensAs"));
        QVERIFY(!r->openWindow("Nothing"));
        QVERIFY(r->outputLog().last().contains("no form named 'Nothing'"));
        QVERIFY(!r->closeForm());
        QVERIFY(r->outputLog().last().contains("no window or dialog is open"));
        r->queueAnswer("ok");
        QCOMPARE(r->openDialog("NameDialog").toString(), QString("ok"));       // checks answer dialogs in advance
        QVERIFY(!r->openDialog("NameDialog").isValid());
    }

    void navigationKinds()
    {
        Project p = sample();
        p.historyButtons = true;
        foreach (const QString &kind, Project::navigations()) {
            p.navigation = kind;
            AppRuntime *r = run(p);
            RuntimeWindow w(r);
            w.resize(900, 600);
            w.show();
            w.activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(&w));
            NavBar *nav = w.navigation();
            QVERIFY2(nav, qPrintable(kind));
            QCOMPARE(nav->forms(), QStringList() << "Main" << "Orders");
            // the pages of the menu, not the windows and dialogs
            QVERIFY(QMetaObject::invokeMethod(nav, "requested", Q_ARG(QString, QString("Orders"))));
            QCOMPARE(r->currentForm(), QString("Orders"));
            QVERIFY(QMetaObject::invokeMethod(nav, "backRequested"));
            QCOMPARE(r->currentForm(), QString("Main"));
            QTest::keyClick(&w, Qt::Key_Right, Qt::AltModifier);
            QTRY_COMPARE(r->currentForm(), QString("Orders"));
            const QImage plain = w.picture();
            QVERIFY(!plain.isNull());
            r->openWindow("Notes");
            QVERIFY(w.picture() != plain);     // with the window in front
        }
    }

    void signingOutClosesTheWindows()
    {
        Project p = sample();
        p.loginRequired = true;
        const QString db = m_tmp.filePath("login.db");
        {
            Database d;
            QVERIFY(d.open(db));
            Auth::UserStore users(&d);
            QVERIFY(users.ensure());
            QVERIFY(users.addUser("ann", "Long-Enough-1", "admin"));
        }
        AppRuntime *r = new AppRuntime(p);
        QString err;
        QVERIFY2(r->start(&err, db), qPrintable(err));
        RuntimeWindow w(r);
        w.show();
        QVERIFY(!r->openWindow("Notes"));      // locked
        QVERIFY2(r->login("ann", "Long-Enough-1", &err), qPrintable(err));
        QVERIFY(r->openWindow("Notes"));
        r->showForm("Orders");
        r->logout();
        QVERIFY(r->openForms().isEmpty());
        QVERIFY(!r->canGo(-1) && !r->canGo(1));
    }

    void savedAndEditedAsText()
    {
        Project p = sample();
        p.navigation = "sidebar";
        p.historyButtons = true;
        p.navigationColor = "#0F766E";
        Project q;
        QVERIFY(Project::fromBytes(p.toBytes(), q));
        QCOMPARE(q.toBytes(), p.toBytes());
        QCOMPARE(q.navigation, QString("sidebar"));
        QCOMPARE(q.form("NameDialog")->opensAs, QString("dialog"));
        QCOMPARE(q.form("NameDialog")->cancelButton, QString("btnCancel"));
        QVERIFY(!q.form("Ask")->resizable && q.form("Orders")->menuGroup == "Sales");
        // a project of an earlier version: tabs or nothing, every form a page
        QByteArray old = Project::createDefault().toBytes();
        QVERIFY(Project::fromBytes(old, q));
        QCOMPARE(q.navigation, QString("tabs"));
        QJsonObject o = QJsonDocument::fromJson(old).object();
        o.remove("navigation");
        o["showFormTabs"] = false;
        QVERIFY(Project::fromBytes(QJsonDocument(o).toJson(), q));
        QCOMPARE(q.navigation, QString("none"));
        // the layout code
        FormModel f = *p.form("NameDialog");
        const QString code = FormCode::generate(f);
        QVERIFY(code.contains("opensAs: \"dialog\"") || code.contains("opensAs: 'dialog'"));
        FormModel g = formOf("NameDialog", "page");
        QString err;
        int line = 0;
        QVERIFY2(FormCode::apply(code, g, &err, &line), qPrintable(err));
        QCOMPARE(g.opensAs, QString("dialog"));
        QCOMPARE(g.acceptButton, QString("btnOK"));
        // a start form that is a dialog: the first page is shown
        p.startForm = "NameDialog";
        QCOMPARE(p.firstPage(), QString("Main"));
    }
};

QTEST_MAIN(TestWindows)
#include "test_windows.moc"
