// Designer (IDE) tests: drives the real main window with simulated mouse/keyboard input.
#include <QtTest>
#include <QDialog>
#include <QPushButton>
#include <QComboBox>
#include <QMessageBox>
#include <QTimer>
#include <QTemporaryDir>
#include <QProcess>
#include <QAbstractButton>
#include <QLabel>

#include "codeeditor.h"
#include "pythonbridge.h"
#include "exportexedialog.h"
#include "onefile.h"
#include "payload.h"
#include "codepanel.h"
#include "layoutcodepanel.h"
#include "sheetbuilderdialog.h"
#include "sheetbuilder.h"
#include "database.h"
#include "designercanvas.h"
#include "mainwindow.h"
#include "propertyeditor.h"
#include "runtime.h"
#include "scripthost.h"
#include "transpiler.h"
#include "theme.h"
#include "auth.h"
#include "snippets.h"

class TestIde : public QObject {
    Q_OBJECT

    static QWidget *surfaceOf(DesignerCanvas *c)
    {
        // the form surface is the widget that contains the preview widgets
        foreach (QWidget *w, c->widget()->findChildren<QWidget *>())
            if (w->parentWidget() == c->widget()) return w;
        return 0;
    }

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName("SGAB-Tests");
        QSettings().clear();
    }

    void addMoveResizeUndo()
    {
        MainWindow w;
        w.show();
        DesignerCanvas *c = w.currentCanvas();
        QVERIFY(c);
        const int before = c->form()->widgets.size();
        QString id = c->addWidget("Button", QPoint(40, 40));
        QCOMPARE(c->form()->widgets.size(), before + 1);
        QCOMPARE(c->selection(), QStringList() << id);
        WidgetItem *it = c->form()->find(id);
        QCOMPARE(it->geometry.topLeft(), QPoint(40, 40));
        QCOMPARE(it->name, QStringLiteral("btn1"));

        // drag the widget by 80,48 with the mouse (snapped to the 8 px grid)
        QWidget *s = surfaceOf(c);
        QVERIFY(s);
        QPoint p = it->geometry.center();
        QTest::mousePress(s, Qt::LeftButton, Qt::NoModifier, p);
        QMouseEvent move(QEvent::MouseMove, p + QPoint(83, 45), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(s, &move);
        QTest::mouseRelease(s, Qt::LeftButton, Qt::NoModifier, p + QPoint(83, 45));
        it = c->form()->find(id);
        QCOMPARE(it->geometry.topLeft(), QPoint(120, 88));

        // resize with the bottom-right handle
        QPoint br = it->geometry.bottomRight();
        QTest::mousePress(s, Qt::LeftButton, Qt::NoModifier, br);
        QMouseEvent rs(QEvent::MouseMove, br + QPoint(40, 16), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(s, &rs);
        QTest::mouseRelease(s, Qt::LeftButton, Qt::NoModifier, br + QPoint(40, 16));
        it = c->form()->find(id);
        QVERIFY2(it->geometry.width() > 100, qPrintable(QString::number(it->geometry.width())));

        // keyboard nudge
        c->setFocus();
        QRect g = it->geometry;
        QTest::keyClick(c, Qt::Key_Right, Qt::ControlModifier);
        QCOMPARE(c->form()->find(id)->geometry.x(), g.x() + 1);

        // undo the nudge, the resize, the move and the add
        w.undo();
        QCOMPARE(w.currentCanvas()->form()->find(id)->geometry, g);
        w.undo();
        w.undo();
        QCOMPARE(w.currentCanvas()->form()->find(id)->geometry.topLeft(), QPoint(40, 40));
        w.undo();
        QVERIFY(w.currentCanvas()->form()->find(id) == 0);
        w.redo();
        QVERIFY(w.currentCanvas()->form()->find(id) != 0);
    }

    void rubberBandAlignCopyPaste()
    {
        MainWindow w;
        w.show();
        DesignerCanvas *c = w.currentCanvas();
        QString a = c->addWidget("LineEdit", QPoint(16, 16));
        QString b = c->addWidget("LineEdit", QPoint(64, 80));
        QString d = c->addWidget("LineEdit", QPoint(200, 300));
        c->setSelection(QStringList());
        QWidget *s = surfaceOf(c);
        // rubber band from (4,4) to (300,120) selects a and b only
        QTest::mousePress(s, Qt::LeftButton, Qt::NoModifier, QPoint(4, 4));
        QMouseEvent mv(QEvent::MouseMove, QPoint(300, 120), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(s, &mv);
        QTest::mouseRelease(s, Qt::LeftButton, Qt::NoModifier, QPoint(300, 120));
        QStringList sel = c->selection();
        QCOMPARE(sel.size(), 2);
        QVERIFY(sel.contains(a) && sel.contains(b) && !sel.contains(d));
        c->setSelection(QStringList() << a << b);
        c->align(DesignerCanvas::AlignLeft);
        QCOMPARE(c->form()->find(b)->geometry.x(), c->form()->find(a)->geometry.x());
        c->copySelection();
        int n = c->form()->widgets.size();
        c->paste();
        QCOMPARE(c->form()->widgets.size(), n + 2);
        QStringList names = w.project().widgetNames();
        names.removeDuplicates();
        QCOMPARE(names.size(), w.project().widgetNames().size());   // pasted widgets got unique names
        c->deleteSelection();
        QCOMPARE(c->form()->widgets.size(), n);
    }

    void propertyEditRenamesCodeAndRuns()
    {
        MainWindow w;
        w.show();
        DesignerCanvas *c = w.currentCanvas();
        QString id = c->addWidget("Button", QPoint(16, 16));
        QString lbl = c->addWidget("Label", QPoint(16, 64));
        c->setSelection(QStringList() << id);
        w.editHandler("btn1", "clicked");
        QVERIFY(w.codePanel()->editor()->toPlainText().contains("function btn1_clicked()"));
        // make the handler set the label text
        QString code = w.codePanel()->editor()->toPlainText();
        code.replace("print('btn1_clicked' );", "lbl1.text = 'clicked!';");
        w.codePanel()->editor()->setPlainText(code);
        // rename the button through the property editor signal path
        PropertyEditor *pe = w.findChild<PropertyEditor *>();
        QVERIFY(pe);
        QMetaObject::invokeMethod(&w, "onWidgetPropertyChanged", Q_ARG(QString, "name"), Q_ARG(QVariant, QVariant("btnGo")));
        QCOMPARE(c->form()->find(id)->name, QStringLiteral("btnGo"));
        w.codePanel()->commit();
        QVERIFY2(w.project().scripts.first().code.contains("function btnGo_clicked()"), qPrintable(w.project().scripts.first().code));
        // other properties
        c->setSelection(QStringList() << lbl);
        QMetaObject::invokeMethod(&w, "onWidgetPropertyChanged", Q_ARG(QString, "fontSize"), Q_ARG(QVariant, QVariant(14)));
        QCOMPARE(c->form()->find(lbl)->props.value("fontSize").toInt(), 14);
        QVERIFY(w.checkScripts());
        // run the app and click the button
        RuntimeWindow *rw = w.runApp();
        QVERIFY(rw);
        QAbstractButton *btn = qobject_cast<QAbstractButton *>(rw->runtime()->widget("btnGo"));
        QVERIFY(btn);
        btn->click();
        QCOMPARE(qobject_cast<QLabel *>(rw->runtime()->widget("lbl1"))->text(), QStringLiteral("clicked!"));
        rw->close();
    }

    void layoutCodeTwoWay()
    {
        MainWindow w;
        w.show();
        DesignerCanvas *c = w.currentCanvas();
        LayoutCodePanel *lp = w.layoutCodePanel();
        QVERIFY(lp);
        // designer -> code: adding and moving a widget rewrites the layout code
        QString id = c->addWidget("Button", QPoint(40, 40));
        QVERIFY2(lp->code().contains("add(\"Button\", \"btn1\", 40, 40,"), qPrintable(lp->code()));
        c->form()->find(id)->geometry.moveTopLeft(QPoint(200, 120));
        QMetaObject::invokeMethod(&w, "onCanvasChanged");
        QVERIFY2(lp->code().contains("add(\"Button\", \"btn1\", 200, 120,"), qPrintable(lp->code()));
        QVERIFY(!lp->hasPendingEdits());

        // code -> designer: a loop creates widgets, a changed line moves/renames, a removed line deletes
        QString code = lp->code();
        code.replace("add(\"Button\", \"btn1\", 200, 120,", "add(\"Button\", \"btn1\", 300, 10,");
        code += "for (var i = 0; i < 3; i++)\n"
                "  add(\"KpiCard\", \"kpi\" + i, 20 + i * 210, 400, 200, 90, { title: \"KPI \" + (i + 1), value: String(i * 10) });\n"
                "add(\"Label\", \"lblInfo\", 20, 520, 300, 24, { text: \"Built from code\", fontSize: 14, bold: true });\n";
        lp->editor()->setPlainText(code);
        QVERIFY(lp->hasPendingEdits());
        QVERIFY(w.applyLayoutCode());
        c = w.currentCanvas();
        QCOMPARE(c->form()->find(id)->geometry.topLeft(), QPoint(300, 10));   // same widget (id kept), moved
        QVERIFY(c->form()->findByName("kpi2"));
        QCOMPARE(c->form()->findByName("kpi2")->geometry.x(), 440);
        QCOMPARE(c->form()->findByName("kpi1")->props.value("title").toString(), QStringLiteral("KPI 2"));
        QCOMPARE(c->form()->findByName("lblInfo")->props.value("fontSize").toInt(), 14);
        QVERIFY(c->form()->findByName("lblInfo")->props.value("bold").toBool());
        // the designer shows them as real preview widgets
        QVERIFY(c->previewWidget(c->form()->findByName("kpi0")->id));

        // removing a line deletes the widget; undo brings it back
        code = lp->code();
        QStringList lines = code.split('\n');
        for (int i = lines.size() - 1; i >= 0; --i) if (lines.at(i).contains("\"lblInfo\"")) lines.removeAt(i);
        lp->editor()->setPlainText(lines.join('\n'));
        QVERIFY(w.applyLayoutCode());
        QVERIFY(!w.currentCanvas()->form()->findByName("lblInfo"));
        w.undo();
        QVERIFY(w.currentCanvas()->form()->findByName("lblInfo"));
        QVERIFY(lp->code().contains("\"lblInfo\""));                       // code follows undo

        // errors are reported with their line and nothing changes
        int n = w.currentCanvas()->form()->widgets.size();
        lp->editor()->setPlainText("form({ title: 'x' });\nadd(\"Button\", \"b\", 1, 2, 3, 4);\nadd(\"NoSuchWidget\", \"q\", 0, 0, 10, 10);\n");
        QVERIFY(!w.applyLayoutCode());
        lp->editor()->setPlainText("add(\"Button\", \"b\", 1, 2, \n syntax error here");
        QVERIFY(!w.applyLayoutCode());
        QCOMPARE(w.currentCanvas()->form()->widgets.size(), n);
        w.refreshLayoutCode(true);
        QVERIFY(!lp->hasPendingEdits());

        // pending layout edits are applied before Run, and the running app shows them
        code = lp->code() + "add(\"Button\", \"btnFromCode\", 500, 500, 140, 32, { text: \"From code\" });\n";
        lp->editor()->setPlainText(code);
        RuntimeWindow *rw = w.runApp();
        QVERIFY(rw);
        QAbstractButton *b = qobject_cast<QAbstractButton *>(rw->runtime()->widget("btnFromCode"));
        QVERIFY(b);
        QCOMPARE(b->text(), QStringLiteral("From code"));
        QVERIFY(w.currentCanvas()->form()->findByName("btnFromCode"));
        rw->close();
    }

    void customSheetDialogAndMacro()
    {
        QTemporaryDir tmp;
        QString dir = QStringLiteral(SGAB_TEST_DATA "/../../examples");
        QFile::copy(dir + "/sales_manager.sgab", tmp.filePath("s.sgab"));
        QFile::copy(dir + "/sales_manager.db", tmp.filePath("sales_manager.db"));
        MainWindow w;
        w.show();
        QVERIFY(w.openProject(tmp.filePath("s.sgab")));
        // design a sheet in the dialog: columns from Sales joined with Targets, a formula, a filter, sort
        SheetBuilderDialog d(w.database(), &w);
        SheetDefinition def;
        def.name = "RegionVsTarget";
        def.from = "Sales";
        SheetJoin j; j.table = "Targets"; j.on = "Region = Region";
        def.joins << j;
        SheetColumn a; a.expr = "[Sales.Region]";
        SheetColumn b; b.title = "Revenue"; b.expr = "=ROUND(SUM([Amount]), 0)";
        SheetColumn c; c.title = "Target"; c.expr = "=MAX([Q1] + [Q2] + [Q3] + [Q4])";
        SheetColumn e; e.title = "Status"; e.expr = "=IF(SUM([Amount]) >= MAX([Q1] + [Q2] + [Q3] + [Q4]), \"OK\", \"BELOW\")";
        def.columns << a << b << c << e;
        def.sort = "Revenue desc";
        d.setDefinition(def);
        QVERIFY(d.preview());
        QVERIFY(d.save());
        QCOMPARE(d.builtTable(), QStringLiteral("RegionVsTarget"));
        QVERIFY(w.database()->hasTable("RegionVsTarget"));
        QCOMPARE(w.database()->columnNames("RegionVsTarget"), QStringList() << "Region" << "Revenue" << "Target" << "Status");
        QVERIFY(w.database()->scalar("SELECT COUNT(*) FROM RegionVsTarget WHERE Status IN ('OK', 'BELOW')").toInt() > 0);
        // a VBA macro changes the custom sheet; it runs from the Macros command in the running app
        ScriptModule m;
        m.language = "vba";
        m.name = "SheetMacros";
        m.code = "Sub MarkTop()\n    Worksheets(\"RegionVsTarget\").Range(\"D2\").Value = \"TOP\"\nEnd Sub\n";
        w.project().scripts << m;
        w.codePanel()->setProject(&w.project());
        QVERIFY(w.runMacro("MarkTop"));
        QCOMPARE(w.database()->scalar("SELECT Status FROM RegionVsTarget ORDER BY _id LIMIT 1").toString(), QStringLiteral("TOP"));
        if (w.runningApp()) w.runningApp()->close();
    }

    void saveOpenRoundTrip()
    {
        QTemporaryDir tmp;
        QString path = tmp.filePath("app.sgab");
        // (saving an unsaved project asks for a file name, so the project is saved through its API here)
        MainWindow w2;
        w2.show();
        w2.database()->exec("CREATE TABLE t (a INTEGER, b TEXT)");
        w2.currentCanvas()->addWidget("KpiCard", QPoint(8, 8));
        w2.codePanel()->commit();
        Project p = w2.project();
        p.setDatabasePath(tmp.filePath("app.db"));
        QFile::copy(w2.database()->path(), tmp.filePath("app.db"));
        QVERIFY(p.save(path));
        MainWindow w3;
        QVERIFY(w3.openProject(path));
        QCOMPARE(w3.project().forms.first().widgets.size(), 1);
        QCOMPARE(w3.project().forms.first().widgets.first().type, QStringLiteral("KpiCard"));
        QCOMPARE(QFileInfo(w3.database()->path()).fileName(), QStringLiteral("app.db"));
        QVERIFY(w3.database()->hasTable("t"));
    }

#ifdef Q_OS_UNIX
    // The single-file launcher unpacks every file byte for byte (binary, random, repetitive,
    // empty, nested) into the cache, starts the main program with the arguments and tells it
    // where the user's file is. A second start reuses the cache.
    void singleFileBundleUnpacks()
    {
        const QString launcher = ExportExeDialog::launcherPath();
        QVERIFY2(!launcher.isEmpty(), "sgab_launcher must be built next to the tests");
        QTemporaryDir tmp;
        QList<OneFile::Entry> entries;
        OneFile::Entry m;
        m.path = QStringLiteral("run.sh");
        m.data = "#!/bin/sh\nd=$(dirname \"$0\")\ncp -r \"$d/data\" \"$1/\"\necho \"$SGAB_APP_DIR\" > \"$1/appdir.txt\"\necho \"$2\" > \"$1/arg2.txt\"\n";
        m.flags = OneFile::MainProgram | OneFile::Executable;
        entries << m;
        QByteArray random;
        quint32 seed = 7;
        for (int i = 0; i < 1500000; ++i) { seed = seed * 1103515245u + 12345u; random.append(char((seed >> 16) & 0xFF)); }
        QByteArray text;
        for (int i = 0; i < 60000; ++i) text += "Region,North,Revenue," + QByteArray::number(i % 977) + "\n";
        QFile self(QCoreApplication::applicationFilePath());
        QVERIFY(self.open(QIODevice::ReadOnly));
        QList<QPair<QString, QByteArray> > files;
        files << qMakePair(QStringLiteral("data/binary.bin"), self.readAll()) << qMakePair(QStringLiteral("data/random.bin"), random)
              << qMakePair(QStringLiteral("data/text.csv"), text) << qMakePair(QStringLiteral("data/empty.txt"), QByteArray())
              << qMakePair(QStringLiteral("data/sub/dir/x.txt"), QByteArray("x"));
        for (int i = 0; i < files.size(); ++i) {
            OneFile::Entry e;
            e.path = files.at(i).first;
            e.data = files.at(i).second;
            entries << e;
        }
        const QString exe = tmp.filePath(QStringLiteral("one/App"));
        QDir().mkpath(tmp.filePath(QStringLiteral("one")));
        QString err;
        QVERIFY2(OneFile::build(launcher, exe, QStringLiteral("Bundle test"), entries, 0, &err), qPrintable(err));
        for (int run = 0; run < 2; ++run) {
            const QString outDir = tmp.filePath(QStringLiteral("out%1").arg(run));
            QDir().mkpath(outDir);
            QProcess p;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("XDG_CACHE_HOME"), tmp.filePath(QStringLiteral("cache")));
            p.setProcessEnvironment(env);
            p.start(exe, QStringList() << outDir << QStringLiteral("second arg"));
            QVERIFY(p.waitForFinished(60000));
            QCOMPARE(p.exitCode(), 0);
            for (int i = 0; i < files.size(); ++i) {
                QFile f(QDir(outDir).filePath(files.at(i).first));
                QVERIFY2(f.open(QIODevice::ReadOnly), qPrintable(files.at(i).first));
                QVERIFY2(f.readAll() == files.at(i).second, qPrintable(files.at(i).first));
            }
            QFile a(QDir(outDir).filePath(QStringLiteral("appdir.txt")));
            QVERIFY(a.open(QIODevice::ReadOnly));
            QCOMPARE(QString::fromLocal8Bit(a.readAll()).trimmed(), tmp.filePath(QStringLiteral("one")));
            QFile b(QDir(outDir).filePath(QStringLiteral("arg2.txt")));
            QVERIFY(b.open(QIODevice::ReadOnly));
            QCOMPARE(QString::fromLocal8Bit(b.readAll()).trimmed(), QStringLiteral("second arg"));
        }
        // unpacked once, into one folder named after the app
        QDir cache(tmp.filePath(QStringLiteral("cache/sgab-apps/Bundle test")));
        QCOMPARE(cache.entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 1);
        // a damaged file is refused with a message instead of running anything
        QFile f(exe);
        QVERIFY(f.open(QIODevice::ReadWrite));
        f.seek(QFileInfo(launcher).size() + 100);
        f.write("garbage!");
        f.close();
        QProcess p;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("XDG_CACHE_HOME"), tmp.filePath(QStringLiteral("cache2")));
        p.setProcessEnvironment(env);
        p.start(exe, QStringList() << tmp.filePath(QStringLiteral("out_bad")));
        QVERIFY(p.waitForFinished(60000));
        QVERIFY(p.exitCode() != 0);
    }
#endif

    // Export as one file: the bundle holds the player with the app payload and starts it.
    void singleFileExportRuns()
    {
        Project project;
        QString err;
        QVERIFY2(Project::load(QStringLiteral(SGAB_TEST_DATA "/../../examples/sales_manager.sgab"), project, &err), qPrintable(err));
        QTemporaryDir tmp;
#ifdef Q_OS_WIN
        const QString exe = tmp.filePath(QStringLiteral("Sales.exe"));
#else
        const QString exe = tmp.filePath(QStringLiteral("Sales"));
#endif
        QStringList log;
        QVERIFY2(ExportExeDialog::exportApp(project, project.databasePath(), exe, true, true, true, &log, &err, true), qPrintable(err));
        QVERIFY(log.join(QLatin1Char('\n')).contains(QStringLiteral("single-file")));
        QString name;
        QList<OneFile::Entry> entries;
        QVERIFY2(OneFile::read(exe, &name, &entries, &err), qPrintable(err));
        QCOMPARE(name, project.name);
        QVERIFY(!entries.isEmpty());
        QCOMPARE(int(entries.first().flags & OneFile::MainProgram), int(OneFile::MainProgram));
        QCOMPARE(entries.first().path, QFileInfo(exe).fileName());
        QFile inner(tmp.filePath(QStringLiteral("inner")));
        QVERIFY(inner.open(QIODevice::WriteOnly));
        inner.write(entries.first().data);
        inner.close();
        Payload::Content content;
        QVERIFY2(Payload::readFromExecutable(inner.fileName(), content, &err), qPrintable(err));
        QCOMPARE(content.project.forms.size(), project.forms.size());
        QVERIFY(!content.database.isEmpty());
        // only this one file is written: no DLLs or folders next to it
        QCOMPARE(QDir(tmp.path()).entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot).size(), 2);   // + "inner"
        // start it: --data-path prints where the app keeps its data and exits
        QProcess p;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("XDG_CACHE_HOME"), tmp.filePath(QStringLiteral("cache")));
        env.insert(QStringLiteral("XDG_DATA_HOME"), tmp.filePath(QStringLiteral("data")));
        env.insert(QStringLiteral("LOCALAPPDATA"), tmp.filePath(QStringLiteral("local")));
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        p.setProcessEnvironment(env);
        p.start(exe, QStringList() << QStringLiteral("--data-path"));
        QVERIFY(p.waitForFinished(120000));
        QCOMPARE(p.exitCode(), 0);
    }

    // Switching a module's language converts its code: the dialog shows both versions, Apply
    // switches the module, and the converted macro runs in the app.
    void convertModuleLanguage()
    {
        QTemporaryDir tmp;
        QString dir = QStringLiteral(SGAB_TEST_DATA "/../../examples");
        QFile::copy(dir + "/sales_manager.sgab", tmp.filePath("s.sgab"));
        QFile::copy(dir + "/sales_manager.db", tmp.filePath("sales_manager.db"));
        QFile::copy(dir + "/sales_data.xlsx", tmp.filePath("sales_data.xlsx"));
        MainWindow w;
        w.show();
        QVERIFY(w.openProject(tmp.filePath("s.sgab")));
        CodePanel *cp = w.codePanel();
        cp->selectModule("SheetMacros");
        QCOMPARE(cp->editor()->language(), QStringLiteral("vba"));
        // choosing Python in the language box converts the code right away (no dialog)
        QComboBox *lang = 0;
        foreach (QComboBox *c, cp->findChildren<QComboBox *>()) if (c->findData("python") >= 0) lang = c;
        QVERIFY(lang);
        lang->setCurrentIndex(lang->findData("python"));
        QVERIFY(!QApplication::activeModalWidget());
        QVERIFY(cp->editor()->toPlainText().contains("def MarkTargets():"));
        QVERIFY(cp->notice().startsWith("Converted from VBA"));
        // Ctrl+Z right after goes back to the VBA code
        QTest::keyClick(cp->editor(), Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(cp->editor()->language(), QStringLiteral("vba"));
        QVERIFY(cp->editor()->toPlainText().contains("Sub MarkTargets()"));
        QCOMPARE(lang->currentData().toString(), QStringLiteral("vba"));
        // and forward again
        lang->setCurrentIndex(lang->findData("python"));
        QCOMPARE(cp->editor()->language(), QStringLiteral("python"));
        const ScriptModule *mod = 0;
        foreach (const ScriptModule &m, w.project().scripts) if (m.name == "SheetMacros") mod = &m;
        QVERIFY(mod && mod->language == "python");
        QVERIFY2(mod->code.contains("def MarkTargets():") && mod->code.contains("ws = Worksheets('RegionSummary')"), qPrintable(mod->code));
        QVERIFY(mod->code.contains("# VBA macros working on sheets like in Excel."));   // comments kept
        // code that cannot be read stays exactly as it is, with a short note
        cp->selectModule("Main");
        const QString broken = cp->editor()->toPlainText() + "\nfunction broken( {\n";
        cp->editor()->setPlainText(broken);
        lang->setCurrentIndex(lang->findData("csharp"));
        QVERIFY(!QApplication::activeModalWidget());
        QCOMPARE(cp->editor()->language(), QStringLiteral("javascript"));
        QCOMPARE(cp->editor()->toPlainText(), broken);
        QVERIFY2(cp->notice().startsWith("Not converted"), qPrintable(cp->notice()));
        cp->editor()->setPlainText(broken.left(broken.size() - QString("\nfunction broken( {\n").size()));
        cp->commit();
        cp->selectModule("SheetMacros");
        if (!PythonBridge::isAvailable()) return;
        // the converted Python macro does what the VBA one did
        SheetBuilder::rebuildAll(*w.database());
        RuntimeWindow *rw = w.runApp();
        QVERIFY(rw);
        QVERIFY(rw->runtime()->runMacro("MarkTargets"));
        QVERIFY(rw->runtime()->scripts()->waitForPython(20000));
        QApplication::processEvents();
        Database *db = rw->runtime()->database();
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM RegionSummary WHERE Status = '-'").toInt(), 0);
        QVERIFY(db->scalar("SELECT COUNT(*) FROM RegionSummary WHERE Status LIKE 'BELOW %' OR Status = 'OK' OR Status = 'no target'").toInt() > 0);
        QVERIFY2(!rw->runtime()->outputLog().join("\n").contains("ERROR"), qPrintable(rw->runtime()->outputLog().join("\n")));
        rw->close();
    }

    void exampleOpensInDesigner()
    {
        QTemporaryDir tmp;
        QString dir = QStringLiteral(SGAB_TEST_DATA "/../../examples");
        QFile::copy(dir + "/sales_manager.sgab", tmp.filePath("s.sgab"));
        QFile::copy(dir + "/sales_manager.db", tmp.filePath("sales_manager.db"));
        MainWindow w;
        w.show();
        QVERIFY(w.openProject(tmp.filePath("s.sgab")));
        QCOMPARE(w.project().forms.size(), 6);
        QVERIFY(w.checkScripts());
        // the AI Assistant widget shows a preview in the designer
        DesignerCanvas *ai = w.canvas("AiInsights");
        QVERIFY(ai);
        QVERIFY(!ai->grabForm().isNull());
        // the designer previews real data
        DesignerCanvas *c = w.canvas("Dashboard");
        QVERIFY(c);
        QImage img = c->grabForm();
        QVERIFY(img.width() == 1180 && img.height() == 760);
        // each translated module is valid JavaScript
        foreach (const ScriptModule &m, w.project().scripts) {
            if (m.language == "javascript" || m.language == "python") continue;
            Transpiler::Result r = Transpiler::toJavaScript(m.code, m.language, w.project().widgetNames());
            QVERIFY2(r.ok(), qPrintable(m.name + ": " + r.errors.join("; ")));
        }
    }
    // Sign-in: Form > Add login screen makes a login form, turns sign-in on and creates the first
    // administrator; the secure example opens, runs and only shows its forms after signing in.
    void addLoginScreenAndSecureExample()
    {
        QTemporaryDir tmp;
        QString dir = QStringLiteral(SGAB_TEST_DATA "/../../examples");
        QFile::copy(dir + "/sales_manager.sgab", tmp.filePath("s.sgab"));
        QFile::copy(dir + "/sales_manager.db", tmp.filePath("sales_manager.db"));
        MainWindow w;
        w.show();
        QVERIFY(w.openProject(tmp.filePath("s.sgab")));
        const QString lf = w.addLoginScreen(false, "chief", "Chief-pass-1");
        QCOMPARE(lf, QStringLiteral("Login"));
        QVERIFY(w.project().loginRequired);
        QCOMPARE(w.project().loginForm, lf);
        QVERIFY(w.canvas(lf));
        QVERIFY(!w.canvas(lf)->grabForm().isNull());
        QCOMPARE(Auth::UserStore(w.database()).user("chief").role, QStringLiteral("admin"));
        // a second call does not add another form
        QCOMPARE(w.addLoginScreen(false), lf);
        QCOMPARE(w.project().forms.size(), 7);
        // running it shows only the login form until someone signs in
        RuntimeWindow *run = w.runApp();
        QVERIFY(run);
        AppRuntime *rt = run->runtime();
        QCOMPARE(rt->currentForm(), lf);
        QString err;
        QVERIFY2(rt->login("chief", "Chief-pass-1", &err), qPrintable(err));
        QCOMPARE(rt->currentForm(), w.project().startForm);
        run->close();
        w.discardChanges();

        // the secure example
        QFile::copy(dir + "/sales_manager_secure.sgab", tmp.filePath("secure.sgab"));
        QFile::copy(dir + "/sales_manager_secure.db", tmp.filePath("sales_manager_secure.db"));
        MainWindow w2;
        w2.show();
        QVERIFY(w2.openProject(tmp.filePath("secure.sgab")));
        QVERIFY(w2.project().loginRequired);
        QVERIFY(w2.checkScripts());
        QCOMPARE(Auth::UserStore(w2.database()).count(), 3);
        RuntimeWindow *run2 = w2.runApp();
        QVERIFY(run2);
        QVERIFY(run2->runtime()->isLocked());
        QVERIFY(run2->runtime()->login("viewer", "Viewer-2024!", &err));
        QVERIFY(!run2->runtime()->canOpenForm("Editor"));
        QVERIFY(!run2->runtime()->canOpenForm("Users"));
        QVERIFY(run2->runtime()->login("admin", "Admin-2024!", &err));
        QVERIFY(run2->runtime()->canOpenForm("Users"));
        run2->close();

        // the sign-in snippets translate in every language
        foreach (const QString &lang, Project::languages()) {
            if (lang == QLatin1String("python")) continue;
            foreach (const Snippet &sn, Snippets::forLanguage(lang)) {
                if (!sn.title.startsWith(QLatin1String("Sign-in"))) continue;
                Transpiler::Result r = Transpiler::toJavaScript(sn.code, lang, QStringList() << "btnDelete" << "txtUser" << "txtPassword" << "lblError");
                QVERIFY2(r.ok(), qPrintable(lang + ": " + r.errors.join("; ")));
            }
        }
    }

    // Light and dark mode: the builder follows the theme, user forms keep their light design,
    // the choice is remembered, and every panel re-colours without a restart.
    void lightAndDarkTheme()
    {
        MainWindow w;
        w.show();
        w.setThemeMode(Theme::Dark);
        QVERIFY(Theme::isDark());
        QCOMPARE(Theme::savedMode(), Theme::Dark);
        QVERIFY(QApplication::palette().color(QPalette::Window).lightness() < 60);
        QVERIFY(qApp->styleSheet().contains("sgabForm"));
        DesignerCanvas *c = w.currentCanvas();
        QVERIFY(c);
        QString id = c->addWidget("Label", QPoint(30, 30));
        QApplication::processEvents();
        QWidget *surface = surfaceOf(c);
        QVERIFY(surface && surface->property("sgabForm").toBool());
        QLabel *lbl = 0;
        foreach (QLabel *l, surface->findChildren<QLabel *>()) if (l->isVisible()) { lbl = l; break; }
        QVERIFY(lbl);
        lbl->ensurePolished();
        // dark text on the light form, not the dark theme's light text
        QVERIFY2(lbl->palette().color(QPalette::WindowText).lightness() < 100, qPrintable(lbl->palette().color(QPalette::WindowText).name()));
        QVERIFY(Theme::html("<b style='color:@@accent@@'>x</b>").contains(Theme::hex("accent")));
        QVERIFY(!Theme::html("@@accent@@ @@nope@@").contains("@@accent@@"));
        w.setThemeMode(Theme::Light);
        QVERIFY(!Theme::isDark());
        QVERIFY(QApplication::palette().color(QPalette::Window).lightness() > 200);
        QCOMPARE(Theme::modeFromName("system"), Theme::System);
        Q_UNUSED(id);
        w.discardChanges();
    }
};

QTEST_MAIN(TestIde)
#include "test_ide.moc"
