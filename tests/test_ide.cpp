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
#include "griddialogs.h"
#include "designercanvas.h"
#include "designerruler.h"
#include <QAction>
#include "mainwindow.h"
#include "propertyeditor.h"
#include "runtime.h"
#include "scripthost.h"
#include "transpiler.h"
#include "theme.h"
#include "auth.h"
#include "snippets.h"
#include "apicatalog.h"
#include <QJSEngine>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QStandardPaths>

class TestIde : public QObject {
    Q_OBJECT

    static QWidget *surfaceOf(DesignerCanvas *c)
    {
        // the form surface is the widget that contains the preview widgets
        foreach (QWidget *w, c->widget()->findChildren<QWidget *>())
            if (w->parentWidget() == c->widget()) return w;
        return 0;
    }

    static void drag(QWidget *w, const QPoint &from, const QPoint &to, Qt::KeyboardModifiers mods = Qt::NoModifier)
    {
        QTest::mousePress(w, Qt::LeftButton, mods, from);
        QMouseEvent move(QEvent::MouseMove, to, w->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, mods);
        QApplication::sendEvent(w, &move);
        QTest::mouseRelease(w, Qt::LeftButton, mods, to);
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

    void columnEditorOfADataGrid()
    {
        QTemporaryDir dir;              // a copy: opening a project may write to its database
        foreach (const QString &f, QStringList() << "table_studio.sgab" << "table_studio.db")
            QVERIFY(QFile::copy(QFINDTESTDATA("../examples/" + f), dir.filePath(f)));
        MainWindow w;
        w.show();
        QVERIFY(w.openProject(dir.filePath("table_studio.sgab")));
        w.setThemeMode(Theme::Dark);
        DesignerCanvas *c = w.currentCanvas();
        QString id;
        foreach (const WidgetItem &i, c->form()->widgets) if (i.type == "DataGrid") id = i.id;
        QVERIFY(!id.isEmpty());
        c->setSelection(QStringList() << id);
        const QString before = c->form()->find(id)->props.value("columnSettings").toString();
        QApplication::processEvents();
        PropertyEditor *pe = w.findChild<PropertyEditor *>();
        QToolButton *more = 0;
        foreach (QToolButton *b, pe->findChildren<QToolButton *>()) if (b->text() == "..." && b->property("sgabKey").toString() == "columnSettings") more = b;
        QVERIFY(more);
        bool seen = false;
        QTimer::singleShot(100, [&seen]() {
            GridColumnsDialog *d = qobject_cast<GridColumnsDialog *>(QApplication::activeModalWidget());
            if (!d) { if (QWidget *m = QApplication::activeModalWidget()) m->close(); return; }
            seen = true;
            const QString shot = QString::fromLocal8Bit(qgetenv("SGAB_TEST_SHOT"));
            if (!shot.isEmpty()) d->grab().save(shot);
            QPlainTextEdit *rules = d->findChild<QPlainTextEdit *>();
            rules->appendPlainText("Quantity > 5 : italic");
            d->accept();
        });
        more->click();
        QVERIFY(seen);
        QApplication::processEvents();
        QVERIFY(c->form()->find(id)->props.value("conditionalFormats").toString().contains("Quantity > 5 : italic"));
        QCOMPARE(c->form()->find(id)->props.value("columnSettings").toString(), before);     // untouched settings stay as written
        w.setThemeMode(Theme::Light);
        w.discardChanges();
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
#ifndef SGAB_NO_LLM
        foreach (const WidgetItem &p, w.project().form(lf)->widgets)
            if (p.type == QLatin1String("LoginPanel")) QVERIFY(p.prop("faceSignIn").toBool() && p.prop("fingerprintSignIn").toBool());
#endif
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
#ifndef SGAB_NO_LLM
        // an exported app with a Face button carries the face model, and no face that was set up in the builder
        {
            Auth::UserStore st(w2.database());
            QString e;
            QVERIFY2(st.setKey("demo", Auth::FaceKey, "a face", &e), qPrintable(e));
            QStringList log;
            const QString out = tmp.filePath("exported/Secure.exe");
            QVERIFY2(ExportExeDialog::exportApp(w2.project(), w2.project().databasePath(), out, true, true, false, &log, &e, false), qPrintable(e));
            QVERIFY(QFileInfo(tmp.filePath("exported/face.sgm")).size() > 5000000);
            Payload::Content content;
            QVERIFY2(Payload::readFromExecutable(out, content, &e), qPrintable(e));
            QFile f(tmp.filePath("exported.db"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(content.database);
            f.close();
            Database db;
            QVERIFY(db.open(tmp.filePath("exported.db")));
            QCOMPARE(Auth::UserStore(&db).count(), 3);
            QVERIFY(Auth::UserStore(&db).keys(Auth::FaceKey).isEmpty());
            QCOMPARE(st.keys(Auth::FaceKey).size(), 1);        // still there in the builder
        }
#endif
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

    // ------------------------------------------------------------ VS Code style editor

    static bool isDeclaration(const QString &code, const QString &lang)
    {
        QString first = code.trimmed().section('\n', 0, 0).trimmed();
        if (lang == "python") return first.startsWith("def ");
        if (lang == "vba") return first.startsWith("Sub ") || first.startsWith("Function ");
        if (lang == "javascript") return first.startsWith("function ");
        if (lang == "r") return first.contains(QRegExp("^\\w+ <- function\\("));
        QRegExp decl("^(void|double|int|bool|auto|string|String|std::string)\\s+\\w+\\s*\\(.*\\)\\s*\\{?$");
        return decl.exactMatch(first);
    }

    static QString wrapStatements(const QString &code, const QString &lang)
    {
        QString body = code;
        QString ind = lang == "python" ? "    " : "    ";
        body.replace("\n", "\n" + ind);
        body = ind + body;
        if (lang == "python") return "def snippet_test():\n" + body + "\n    pass\n";
        if (lang == "vba") return "Sub SnippetTest()\n" + body + "\nEnd Sub\n";
        if (lang == "javascript") return "function snippetTest() {\n" + body + "\n}\n";
        if (lang == "r") return "snippetTest <- function() {\n" + body + "\n}\n";
        return "void snippetTest() {\n" + body + "\n}\n";
    }

    // Every snippet of every language is valid code: it translates (VBA, C#, Java, C++) and the
    // result parses as JavaScript; Python snippets parse with Python when it is installed.
    void snippetsValidInEveryLanguage()
    {
        const QStringList names = QStringList() << "cbo1" << "grid1" << "chart1" << "lblTotal" << "timer1" << "Label1" << "btnSave"
                                                << "btnNew" << "gridSales" << "btnDelete" << "txtUser" << "txtPassword" << "lblError"
                                                << "cboRegion" << "lblGrade" << "ss1" << "chartRegion" << "console1";
        const QString python = QStandardPaths::findExecutable("python3").isEmpty() ? QStandardPaths::findExecutable("python") : QStandardPaths::findExecutable("python3");
        int checked = 0;
        foreach (const QString &lang, Project::languages()) {
            QList<CodeSnippet> all = Snippets::library(lang);
            all += Snippets::forWidget(lang, "btnSave", "Button");
            all += Snippets::forWidget(lang, "gridSales", "DataGrid");
            QVERIFY2(all.size() > 25, qPrintable(lang));
            QSet<QString> prefixes;
            foreach (const CodeSnippet &s, all) {
                QVERIFY2(!prefixes.contains(s.prefix), qPrintable(lang + ": duplicate prefix " + s.prefix));
                prefixes.insert(s.prefix);
                QVERIFY2(!s.title.isEmpty() && !s.category.isEmpty(), qPrintable(s.prefix));
                const QString plain = Snippets::plainBody(s.body);
                QVERIFY2(!plain.contains("${") && !plain.contains("$0") && !plain.contains("$1"), qPrintable(lang + " " + s.prefix + ": " + plain));
                const QString code = isDeclaration(plain, lang) ? plain : wrapStatements(plain, lang);
                if (lang == "python") {
                    if (python.isEmpty()) continue;
                    QProcess p;
                    p.start(python, QStringList() << "-c" << "import ast,sys; ast.parse(sys.stdin.read())");
                    QVERIFY(p.waitForStarted());
                    p.write(code.toUtf8());
                    p.closeWriteChannel();
                    QVERIFY(p.waitForFinished());
                    QVERIFY2(p.exitCode() == 0, qPrintable(s.prefix + ":\n" + code + "\n" + QString::fromUtf8(p.readAllStandardError())));
                } else {
                    Transpiler::Result r = Transpiler::toJavaScript(code, lang, names);
                    QVERIFY2(r.ok(), qPrintable(lang + " " + s.prefix + ":\n" + code + "\n" + r.errors.join("; ")));
                    QJSEngine js;
                    QJSValue v = js.evaluate("(function () {\n" + r.js + "\n})");
                    QVERIFY2(!v.isError(), qPrintable(lang + " " + s.prefix + ": " + v.toString() + "\n" + r.js));
                }
                ++checked;
            }
        }
        QVERIFY(checked > 150);
    }

    // ... and runs: on the example data, with the widgets the snippets name.
    void snippetsRunInEveryLanguage_data()
    {
        QTest::addColumn<QString>("lang");
        foreach (const QString &l, Project::languages()) QTest::newRow(qPrintable(l)) << l;
    }
    void snippetsRunInEveryLanguage()
    {
        QFETCH(QString, lang);
        if (lang == "python" && !PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        QTemporaryDir tmp;
        QVERIFY(QFile::copy(QStringLiteral(SGAB_TEST_DATA "/../../examples/sales_manager.db"), tmp.filePath("x.db")));
        QFile::setPermissions(tmp.filePath("x.db"), QFile::ReadOwner | QFile::WriteOwner);
        const QString before = QDir::currentPath();
        QDir::setCurrent(tmp.path());                      // snippets that write a file write it there
        Project p;
        FormModel f;
        f.name = "Main";
        const char *widgets[][2] = { { "cbo1", "ComboBox" }, { "grid1", "DataGrid" }, { "chart1", "Chart" }, { "timer1", "Timer" }, { "lblTotal", "Label" },
            { "Label1", "Label" }, { "lblGrade", "Label" }, { "btnDelete", "Button" }, { "btnSave", "Button" }, { "txtUser", "LineEdit" }, { "txtPassword", "LineEdit" },
            { "lblError", "Label" }, { "lblInfo", "Label" }, { "list1", "CardList" }, { "av1", "Avatar" }, { "rate1", "Rating" }, { "ring1", "ProgressRing" },
            { "badge1", "Badge" }, { "steps1", "Steps" }, { "tags1", "Chips" }, { "tab1", "TabBar" }, { "bar1", "AppBar" }, { "ss1", "Spreadsheet" } };
        for (unsigned i = 0; i < sizeof(widgets) / sizeof(widgets[0]); ++i) {
            WidgetItem w;
            w.name = widgets[i][0];
            w.type = widgets[i][1];
            w.geometry = QRect(0, 0, 200, 100);
            f.widgets << w;
        }
        p.forms << f;
        FormModel f2;
        f2.name = "Form2";
        p.forms << f2;
        QStringList problems;
        int ran = 0;
        AppRuntime *rt = 0;
        foreach (const CodeSnippet &s, Snippets::library(lang)) {
            const QString plain = Snippets::plainBody(s.body);
            // placeholders that are not values of this project, files, and endless loops
            if (plain.contains("condition") || plain.contains("C:/") || plain.contains("C:\\") || plain.contains("items") || s.prefix == "switch" || s.prefix == "gridf"
                || s.prefix == "settext" || s.prefix == "agg" || plain.contains("picture.png") || plain.contains("Worksheets(") || plain.contains("ActiveSheet")) {
                if (!(plain.contains("setItems") && !plain.contains("C:/"))) continue;
            }
            const bool declares = isDeclaration(plain, lang);
            if (declares) continue;
            delete rt;
            ScriptModule m;
            m.name = "Snippet";
            m.language = lang;
            m.code = wrapStatements(plain, lang);
            Project q = p;
            q.scripts << m;
            rt = new AppRuntime(q);
            rt->setHeadless(true);
            QString err;
            QVERIFY2(rt->start(&err, tmp.filePath("x.db")), qPrintable(err));
            rt->scripts()->callFunction(lang == "python" ? "snippet_test" : lang == "vba" ? "SnippetTest" : "snippetTest");
            rt->scripts()->waitForPython(20000);
            foreach (const QString &line, rt->outputLog()) if (line.contains("rror")) problems << lang + " " + s.prefix + ": " + line + "\n" + plain;
            ++ran;
        }
        delete rt;
        QDir::setCurrent(before);
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join("\n\n")));
        QVERIFY2(ran > 15, qPrintable(QString::number(ran)));
    }

    void apiCatalogMatchesTheApi()
    {
        ApiCatalog::Member m;
        QVERIFY(ApiCatalog::find("db", "query", "javascript", &m));
        QCOMPARE(m.signature, QString("query(sql, params?)"));
        QVERIFY(!m.doc.isEmpty());
        QVERIFY(ApiCatalog::find("db", "Query", "vba", &m));
        QCOMPARE(m.name, QString("Query"));
        QVERIFY(ApiCatalog::find("app", "createWidget", "javascript", &m));
        QVERIFY(m.signature.startsWith("createWidget(type, name?"));
        QStringList names;
        foreach (const ApiCatalog::Member &x, ApiCatalog::members("auth", "javascript")) names << x.name;
        QVERIFY(names.contains("hasRole") && names.contains("fullName") && !names.contains("HasRole"));
        names.clear();
        foreach (const ApiCatalog::Member &x, ApiCatalog::widgetMembers("Chart", "javascript")) names << x.name;
        QVERIFY(names.contains("setData") && names.contains("text") && !names.contains("setFilter") && !names.contains("getText"));
        names.clear();
        foreach (const ApiCatalog::Member &x, ApiCatalog::widgetMembers("DataGrid", "csharp")) names << x.name;
        QVERIFY(names.contains("SetFilter") && names.contains("SelectedRow") && !names.contains("SetData"));
        names.clear();
        foreach (const ApiCatalog::Member &x, ApiCatalog::widgetMembers("LineEdit", "java")) names << x.name;
        QVERIFY(names.contains("setText") && names.contains("getText"));
        // every API object has documentation for each method
        foreach (const QString &o, ApiCatalog::objects())
            foreach (const ApiCatalog::Member &x, ApiCatalog::members(o, "javascript"))
                QVERIFY2(!x.doc.isEmpty(), qPrintable(o + "." + x.name));
    }

    void editorSuggestions()
    {
        CodeEditor e;
        e.resize(700, 400);
        e.show();
        QMap<QString, QString> types;
        types.insert("gridSales", "DataGrid");
        types.insert("chartRegion", "Chart");
        e.setWidgetTypes(types);
        e.setNamedItems(QStringList() << "Dashboard", QStringList() << "Sales");
        foreach (const QString &lang, Project::languages()) {
            e.setLanguage(lang);
            e.setPlainText(QString());
            e.setFocus();
            const QString dot = lang == "r" ? "$" : ".";
            QTest::keyClicks(&e, "db" + dot);
            QVERIFY2(e.completionVisible(), qPrintable(lang));
            const QStringList l = e.completionLabels();
            const bool pascal = lang == "vba" || lang == "csharp";
            QVERIFY2(l.contains(pascal ? "Query" : "query") && l.contains(pascal ? "Scalar" : "scalar"), qPrintable(lang + ": " + l.join(",")));
            QTest::keyClicks(&e, "sca");
            QCOMPARE(e.completionLabels().first(), QString(pascal ? "Scalar" : "scalar"));
            e.acceptCompletion();
            QVERIFY2(e.toPlainText() == QString("db%2%1(sql)").arg(pascal ? "Scalar" : "scalar", dot), qPrintable(e.toPlainText()));
            QCOMPARE(e.textCursor().selectedText(), QString("sql"));   // the parameter is a field
            QVERIFY(e.snippetActive());
            QVERIFY2(e.parameterHint().contains("sql"), qPrintable(e.parameterHint()));
            QTest::keyClick(&e, Qt::Key_Escape);   // first closes the parameter info, then leaves the fields
            QTest::keyClick(&e, Qt::Key_Escape);
            QVERIFY(!e.snippetActive());
            // widget members follow the widget type
            e.setPlainText(QString());
            QTest::keyClicks(&e, "gridSales" + dot);
            QStringList g = e.completionLabels();
            QVERIFY2(g.contains(pascal ? "SetFilter" : "setFilter") && !g.contains(pascal ? "SetData" : "setData"), qPrintable(lang + ": " + g.join(",")));
            e.setPlainText(QString());
            QTest::keyClicks(&e, "chartRegion" + dot);
            QVERIFY(e.completionLabels().contains(pascal ? "SetData" : "setData"));
            // words: widgets, objects, keywords, snippets, tables
            e.setPlainText(QString());
            QTest::keyClicks(&e, "gri");
            QVERIFY(e.completionLabels().contains("gridSales"));
            e.setPlainText(QString());
            QTest::keyClicks(&e, "dbq");
            QVERIFY2(e.completionLabels().first() == "dbq", qPrintable(e.completionLabels().join(",")));
            e.acceptCompletion();
            QVERIFY2(e.toPlainText().contains("SELECT * FROM Sales WHERE Amount > ?"), qPrintable(e.toPlainText()));
            QCOMPARE(e.textCursor().selectedText(), QString("Sales"));
            e.leaveSnippet();
            // nothing pops up inside strings and comments
            e.setPlainText(QString());
            QTest::keyClicks(&e, lang == "vba" ? "x = \"gri" : (lang == "python" || lang == "r" ? "# gri" : "// gri"));
            QVERIFY2(!e.completionVisible(), qPrintable(lang));
            QTest::keyClick(&e, Qt::Key_Escape);
        }
        // R: names with dots, its own functions, and $ only after a name
        e.setLanguage("r");
        e.setPlainText(QString());
        QTest::keyClicks(&e, "as.num");
        QCOMPARE(e.completionLabels().value(0), QString("as.numeric"));
        e.acceptCompletion();
        QCOMPARE(e.toPlainText(), QString("as.numeric(x)"));
        QVERIFY2(e.parameterHint().contains("Converts to a number"), qPrintable(e.parameterHint()));
        e.leaveSnippet();
        e.setPlainText(QString());
        QTest::keyClicks(&e, "x <- sprin");
        QVERIFY(e.completionLabels().contains("sprintf"));
        QTest::keyClick(&e, Qt::Key_Escape);
        // Ctrl+J lists every snippet
        e.setLanguage("javascript");
        e.setPlainText(QString());
        QTest::keyClick(&e, Qt::Key_J, Qt::ControlModifier);
        QVERIFY(e.completionVisible());
        QVERIFY(e.completionLabels().contains("fore") && e.completionLabels().contains("gridSales_selected"));
        e.acceptCompletion(e.completionLabels().indexOf("fore"));
        QVERIFY2(e.toPlainText().startsWith("items.forEach(function (item) {"), qPrintable(e.toPlainText()));
    }

    void editorSnippetFields()
    {
        CodeEditor e;
        e.resize(700, 400);
        e.show();
        e.setLanguage("javascript");
        e.setFocus();
        e.insertSnippet("for (var ${1:i} = 0; $1 < ${2:10}; $1++) {\n    $0\n}");
        QCOMPARE(e.textCursor().selectedText(), QString("i"));
        QTest::keyClicks(&e, "row");
        QCOMPARE(e.toPlainText().section('\n', 0, 0), QString("for (var row = 0; row < 10; row++) {"));   // mirrors follow
        QTest::keyClick(&e, Qt::Key_Tab);
        QCOMPARE(e.textCursor().selectedText(), QString("10"));
        QTest::keyClick(&e, Qt::Key_Backtab);
        QCOMPARE(e.textCursor().selectedText(), QString("row"));
        QTest::keyClick(&e, Qt::Key_Tab);
        QTest::keyClick(&e, Qt::Key_Tab);   // to $0: inside the loop
        QVERIFY(!e.snippetActive());
        QCOMPARE(e.textCursor().blockNumber(), 1);
        QCOMPARE(e.textCursor().positionInBlock(), 4);
        // the indentation of the line is kept on every line of the snippet
        e.setPlainText("function f() {\n    \n}");
        QTextCursor c(e.document()->findBlockByNumber(1));
        c.movePosition(QTextCursor::EndOfBlock);
        e.setTextCursor(c);
        e.insertSnippet("if (${1:ok}) {\n    $0\n}");
        QCOMPARE(e.toPlainText(), QString("function f() {\n    if (ok) {\n        \n    }\n}"));
        e.leaveSnippet();
        // prefix + Tab expands in every language
        foreach (const QString &lang, Project::languages()) {
            e.setLanguage(lang);
            e.setPlainText(QString());
            QTest::keyClicks(&e, "fore");
            QTest::keyClick(&e, Qt::Key_Escape);   // close the list: Tab alone expands the prefix too
            QTest::keyClick(&e, Qt::Key_Tab);
            QVERIFY2(e.snippetActive(), qPrintable(lang + ": " + e.toPlainText()));
            QCOMPARE(e.textCursor().selectedText(), QString("items"));
            QVERIFY(!e.toPlainText().contains("$"));
            e.leaveSnippet();
        }
    }

    void editorCommands()
    {
        CodeEditor e;
        e.resize(700, 400);
        e.show();
        e.setFocus();
        e.setLanguage("javascript");
        // auto-closing pairs, typing over the closing character, deleting a pair
        e.setPlainText(QString());
        QTest::keyClicks(&e, "f(");
        QCOMPARE(e.toPlainText(), QString("f()"));
        QTest::keyClicks(&e, "'a");
        QCOMPARE(e.toPlainText(), QString("f('a')"));
        QTest::keyClicks(&e, "')");
        QCOMPARE(e.toPlainText(), QString("f('a')"));
        QCOMPARE(e.textCursor().position(), 6);
        e.setPlainText("x");
        e.moveCursor(QTextCursor::End);
        QTest::keyClicks(&e, "[");
        QTest::keyClick(&e, Qt::Key_Backspace);
        QCOMPARE(e.toPlainText(), QString("x"));
        // Enter between braces
        e.setPlainText(QString());
        QTest::keyClicks(&e, "if (a) {");
        QTest::keyClick(&e, Qt::Key_Return);
        QCOMPARE(e.toPlainText(), QString("if (a) {\n    \n}"));
        // surround a selection
        e.setPlainText("abc");
        e.selectAll();
        QTest::keyClicks(&e, "(");
        QCOMPARE(e.toPlainText(), QString("(abc)"));
        // comment toggling in each comment style
        struct C { const char *lang, *code, *commented; };
        const C cs[] = { { "javascript", "a();\n  b();", "// a();\n//   b();" }, { "python", "a()\nb()", "# a()\n# b()" }, { "vba", "a\nb", "' a\n' b" } };
        for (unsigned i = 0; i < sizeof(cs) / sizeof(cs[0]); ++i) {
            e.setLanguage(cs[i].lang);
            e.setPlainText(cs[i].code);
            e.selectAll();
            QTest::keyClick(&e, Qt::Key_Slash, Qt::ControlModifier);
            QCOMPARE(e.toPlainText(), QString(cs[i].commented));
            e.selectAll();
            QTest::keyClick(&e, Qt::Key_Slash, Qt::ControlModifier);
            QCOMPARE(e.toPlainText(), QString(cs[i].code));
        }
        // move, copy and delete lines
        e.setLanguage("javascript");
        e.setPlainText("one\ntwo\nthree");
        e.moveCursor(QTextCursor::Start);
        QTest::keyClick(&e, Qt::Key_Down, Qt::AltModifier);
        QCOMPARE(e.toPlainText(), QString("two\none\nthree"));
        QCOMPARE(e.textCursor().blockNumber(), 1);
        QTest::keyClick(&e, Qt::Key_Up, Qt::AltModifier);
        QCOMPARE(e.toPlainText(), QString("one\ntwo\nthree"));
        QTest::keyClick(&e, Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier);
        QCOMPARE(e.toPlainText(), QString("one\none\ntwo\nthree"));
        QCOMPARE(e.textCursor().blockNumber(), 1);
        QTest::keyClick(&e, Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(e.toPlainText(), QString("one\ntwo\nthree"));
        e.undo();
        QCOMPARE(e.toPlainText(), QString("one\none\ntwo\nthree"));
        // find and replace
        e.setPlainText("db.query(a)\ndb.query(b)\nx");
        e.showFind(false);
        QLineEdit *find = e.findChildren<QLineEdit *>().first();
        find->setText("query");
        QCOMPARE(e.findMatchCount(), 2);
        QVERIFY(e.findNext());
        QCOMPARE(e.textCursor().selectedText(), QString("query"));
        QCOMPARE(e.replaceAll("query", "rows"), 2);
        QCOMPARE(e.toPlainText(), QString("db.rows(a)\ndb.rows(b)\nx"));
        e.hideFind();
        // folding by indentation (every language)
        e.setPlainText("function f() {\n    a();\n    if (x) {\n        b();\n    }\n}\nnext();");
        QVERIFY(e.isFoldable(0) && e.isFoldable(2) && !e.isFoldable(1) && !e.isFoldable(6));
        e.toggleFold(0);
        QVERIFY(e.isFolded(0));
        QVERIFY(!e.document()->findBlockByNumber(3).isVisible());
        QVERIFY(e.document()->findBlockByNumber(5).isVisible());   // the closing brace stays
        e.toggleFold(0);
        QVERIFY(!e.isFolded(0) && e.document()->findBlockByNumber(3).isVisible());
        e.foldAll();
        QVERIFY(e.isFolded(0));
        // moving into folded lines opens them
        QTextCursor c(e.document()->findBlockByNumber(3));
        e.setTextCursor(c);
        QVERIFY(e.document()->findBlockByNumber(3).isVisible());
        e.setLanguage("python");
        e.setPlainText("def f():\n    if a:\n        b()\n    c()\nd()");
        QVERIFY(e.isFoldable(0) && e.isFoldable(1));
        e.toggleFold(0);
        QVERIFY(!e.document()->findBlockByNumber(3).isVisible() && e.document()->findBlockByNumber(4).isVisible());
        e.unfoldAll();
        QVERIFY(e.document()->findBlockByNumber(3).isVisible());
    }

    void codePanelSnippetExplorer()
    {
        MainWindow w;
        w.show();
        CodePanel *cp = w.codePanel();
        cp->setSnippetPanelVisible(true);
        QVERIFY(cp->snippetPanelVisible());
        foreach (const QString &lang, Project::languages()) {
            ScriptModule m;
            m.name = "Snip_" + lang;
            m.language = lang;
            w.project().scripts << m;
        }
        cp->setProject(&w.project());
        foreach (const QString &lang, Project::languages()) {
            cp->selectModule("Snip_" + lang);
            QCOMPARE(cp->editor()->language(), lang);
            QTreeWidget *t = cp->snippetTree();
            int n = 0;
            for (int i = 0; i < t->topLevelItemCount(); ++i) n += t->topLevelItem(i)->childCount();
            QVERIFY2(n >= 25, qPrintable(lang));
            cp->snippetSearch()->setText("insert a row");
            int shown = 0;
            for (int i = 0; i < t->topLevelItemCount(); ++i)
                for (int j = 0; j < t->topLevelItem(i)->childCount(); ++j) if (!t->topLevelItem(i)->child(j)->isHidden()) ++shown;
            QCOMPARE(shown, 1);
            cp->snippetSearch()->clear();
            cp->editor()->setPlainText(QString());
            QVERIFY(cp->insertSnippetByPrefix("msg"));
            QVERIFY2(cp->editor()->toPlainText().contains("Saved"), qPrintable(cp->editor()->toPlainText()));
            QVERIFY(cp->cursorStatus().startsWith("Ln 1, Col"));
            QVERIFY(cp->cursorStatus().endsWith(Project::languageLabel(lang)));
        }
        w.discardChanges();
    }

    void rulerUnits()
    {
        QCOMPARE(RulerUnit::number(96, RulerUnit::Pixels), QStringLiteral("96"));
        QCOMPARE(RulerUnit::number(96, RulerUnit::Inches), QStringLiteral("1.00"));
        QCOMPARE(RulerUnit::number(96, RulerUnit::Centimeters), QStringLiteral("2.54"));
        QCOMPARE(RulerUnit::number(96, RulerUnit::Millimeters), QStringLiteral("25.4"));
        QCOMPARE(RulerUnit::number(96, RulerUnit::Points), QStringLiteral("72.0"));
        QCOMPARE(RulerUnit::toPixels(10, RulerUnit::Centimeters), 378);
        QCOMPARE(RulerUnit::nearestTick(103, RulerUnit::Pixels), 105);
        QCOMPARE(RulerUnit::nearestTick(100, RulerUnit::Inches), 96);
        foreach (RulerUnit::Unit u, RulerUnit::all()) QCOMPARE(RulerUnit::fromSymbol(RulerUnit::symbol(u)), u);
    }

    void rulerGuides()
    {
        MainWindow w;
        w.show();
        w.setDesignSplit(900, 0);
        QApplication::processEvents();
        DesignerCanvas *c = w.currentCanvas();
        QWidget *s = surfaceOf(c);
        DesignerRuler *top = c->findChild<DesignerRuler *>("rulerTop"), *left = c->findChild<DesignerRuler *>("rulerLeft");
        QVERIFY(top && left && top->isVisible() && left->isVisible());
        // a position of the form as a point on a widget
        auto at = [s](QWidget *w, int x, int y) { return w->mapFromGlobal(s->mapToGlobal(QPoint(x, y))); };

        // the top ruler gives a horizontal guide, the left ruler a vertical one
        drag(top, QPoint(200, 5), at(top, 150, 99));
        QCOMPARE(c->guides(Qt::Vertical), QList<int>() << 99);
        drag(left, QPoint(5, 60), at(left, 203, 50));
        QCOMPARE(c->guides(Qt::Horizontal), QList<int>() << 203);
        // Shift: on a tick (5 px); dropped back on its ruler: no guide
        drag(top, QPoint(200, 5), at(top, 150, 148), Qt::ShiftModifier);
        QCOMPARE(c->guides(Qt::Vertical), QList<int>() << 99 << 150);
        drag(s, QPoint(400, 150), QPoint(400, -40));
        QCOMPARE(c->guides(Qt::Vertical), QList<int>() << 99);
        // a marker on the top ruler moves the vertical guide
        drag(top, QPoint(at(top, 203, 0).x(), 15), QPoint(at(top, 211, 0).x(), 15));
        QCOMPARE(c->guides(Qt::Horizontal), QList<int>() << 211);

        // widgets stick to the guides, also with the right edge; Alt turns it off
        QString id = c->addWidget("Button", QPoint(40, 40));
        QRect g = c->form()->find(id)->geometry;
        drag(s, g.center(), g.center() + QPoint(211 - 40 + 4, 99 - 40 - 3));
        QCOMPARE(c->form()->find(id)->geometry.topLeft(), QPoint(211, 99));
        g = c->form()->find(id)->geometry;
        drag(s, g.center(), g.center() + QPoint(-g.width() - 3, 200));
        QCOMPARE(c->form()->find(id)->geometry.x() + g.width(), 211);
        g = c->form()->find(id)->geometry;
        drag(s, g.center(), g.center() + QPoint(3, 40), Qt::AltModifier);
        QCOMPARE(c->form()->find(id)->geometry.x() + g.width(), 214);
        c->setSnapToGuides(false);
        g = c->form()->find(id)->geometry;
        drag(s, g.center(), g.center() + QPoint(-2, 40));
        QCOMPARE(c->form()->find(id)->geometry.x() % c->gridSize(), 0);
        c->setSnapToGuides(true);

        // undo brings a removed guide back, the project keeps guides
        c->clearGuides();
        QVERIFY(c->guides(Qt::Horizontal).isEmpty() && c->guides(Qt::Vertical).isEmpty());
        w.undo();
        c = w.currentCanvas();
        QCOMPARE(c->guides(Qt::Horizontal), QList<int>() << 211);
        Project back;
        QVERIFY(Project::fromBytes(w.project().toBytes(), back));
        QCOMPARE(back.forms.first().guidesX, QList<int>() << 211);
        QCOMPARE(back.forms.first().guidesY, QList<int>() << 99);
        w.discardChanges();
    }

    // Form > Add pop-up dialog, a button that opens it, renaming, the properties and the navigation of the project
    void dialogsAndWindowsInTheDesigner()
    {
        MainWindow w;
        w.show();
        auto accept = [](const QString &name) {
            QTimer::singleShot(0, [name] {
                QDialog *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!d) return;
                if (QLineEdit *e = d->findChild<QLineEdit *>("formName")) if (!name.isEmpty()) e->setText(name);
                if (QComboBox *c = d->findChild<QComboBox *>("navigation")) c->setCurrentIndex(c->findData("sidebar"));
                d->accept();
            });
        };
        accept(QString());
        w.addDialogForm();
        QCOMPARE(w.project().forms.size(), 2);
        FormModel *f = w.currentCanvas()->form();
        QCOMPARE(f->opensAs, QString("dialog"));
        QCOMPARE(f->widgets.size(), 2);
        QVERIFY(f->findByName(f->acceptButton) && f->findByName(f->cancelButton));
        QCOMPARE(f->findByName(f->acceptButton)->props.value("actionArg").toString(), QString("ok"));
        const QString ok = f->acceptButton, dialog = f->name;
        accept("Notes");
        w.addWindowForm();
        QCOMPARE(w.project().form("Notes")->opensAs, QString("window"));

        // a button on the page that shows the dialog; renaming the dialog changes the button
        w.showFormTab(w.project().forms.first().name);
        WidgetItem b;
        b.id = Project::newId();
        b.type = "Button";
        b.name = "btnAsk";
        b.geometry = QRect(10, 10, 100, 30);
        b.props["action"] = "showForm";
        b.props["actionArg"] = dialog;
        w.currentCanvas()->form()->widgets << b;
        w.showFormTab(dialog);
        w.currentCanvas()->setSelection(QStringList());
        PropertyEditor *props = w.findChild<PropertyEditor *>();
        QVERIFY(props);
        emit props->formPropertyChanged("name", "AskDialog");
        QCOMPARE(w.project().forms.first().findByName("btnAsk")->props.value("actionArg").toString(), QString("AskDialog"));
        QVERIFY(w.project().form("AskDialog"));
        // renaming the OK button keeps Enter working
        w.currentCanvas()->setSelection(QStringList() << w.currentCanvas()->form()->findByName(ok)->id);
        emit props->widgetPropertyChanged("name", "btnFine");
        QCOMPARE(w.currentCanvas()->form()->acceptButton, QString("btnFine"));
        w.currentCanvas()->setSelection(QStringList());
        emit props->formPropertyChanged("icon", "users");
        emit props->formPropertyChanged("inMenu", "yes");
        QVERIFY(w.project().form("AskDialog")->isInMenu());
        QApplication::processEvents();

        accept(QString());
        w.projectSettings();
        QCOMPARE(w.project().navigation, QString("sidebar"));

        // and it runs: the button opens the dialog, Enter closes it with "ok"
        RuntimeWindow *rw = w.runApp();
        QVERIFY(rw);
        AppRuntime *rt = rw->runtime();
        bool open = false;
        QTimer t;
        connect(&t, &QTimer::timeout, [&]() {
            if (!rt->isFormOpen("AskDialog")) return;
            t.stop();
            open = true;
            QTest::keyClick(rt->formWindow("AskDialog"), Qt::Key_Return);
        });
        t.start(10);
        qobject_cast<QAbstractButton *>(rt->widget("btnAsk"))->click();
        QVERIFY(open && !rt->isFormOpen("AskDialog"));
        rw->close();
        w.discardChanges();
    }

    void rulersFollowScrollingAndSettings()
    {
        {
            MainWindow w;
            w.show();
            QTimer::singleShot(0, [] { if (QDialog *d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) d->accept(); });
            w.addForm();
            QCOMPARE(w.project().forms.size(), 2);
            DesignerCanvas *c = w.currentCanvas();
            c->form()->width = 3000;
            c->form()->height = 3000;
            c->syncGeometry();
            QApplication::processEvents();
            c->horizontalScrollBar()->setValue(500);
            c->verticalScrollBar()->setValue(400);
            // dragging out of a ruler still hits the position under the mouse
            DesignerRuler *top = c->findChild<DesignerRuler *>("rulerTop");
            QWidget *s = surfaceOf(c);
            drag(top, QPoint(100, 5), top->mapFromGlobal(s->mapToGlobal(QPoint(700, 450))));
            QCOMPARE(c->guides(Qt::Vertical), QList<int>() << 450);
            // back under the ruler: removed, although that is still on the form
            drag(s, QPoint(700, 450), QPoint(700, 370));
            QVERIFY(c->guides(Qt::Vertical).isEmpty());
            // the unit goes to every form
            c->setRulerUnit(RulerUnit::Centimeters);
            for (int i = 0; i < w.project().forms.size(); ++i)
                QCOMPARE(w.canvas(w.project().forms.at(i).name)->rulerUnit(), RulerUnit::Centimeters);
            c->setRulersVisible(false);
            QVERIFY(!top->isVisible());
            QCOMPARE(c->viewport()->pos(), QPoint(0, 0));
            w.discardChanges();
        }
        // the next start remembers both
        MainWindow w;
        QCOMPARE(w.currentCanvas()->rulerUnit(), RulerUnit::Centimeters);
        QVERIFY(!w.currentCanvas()->rulersVisible());
        w.currentCanvas()->setRulersVisible(true);
        w.currentCanvas()->setRulerUnit(RulerUnit::Pixels);
        w.discardChanges();
    }

    void measureDistances()
    {
        MainWindow w;
        w.show();
        DesignerCanvas *c = w.currentCanvas();
        QString id = c->addWidget("Button", QPoint(80, 80));
        const QRect g = c->form()->find(id)->geometry;
        QWidget *s = surfaceOf(c);
        c->setMeasuring(true);
        drag(s, QPoint(20, 30), QPoint(320, 430), Qt::AltModifier);
        QCOMPARE(c->measuredLine(), QLineF(20, 30, 320, 430));
        QCOMPARE(c->measuredLine().length(), 500.0);
        // from the form's edge to the button: both ends stick, Shift keeps it straight
        drag(s, QPoint(3, 90), QPoint(78, 93), Qt::ShiftModifier);
        QCOMPARE(c->measuredLine(), QLineF(0, 90, 80, 90));
        // nothing was moved, and Esc goes back to selecting
        QCOMPARE(c->form()->find(id)->geometry, g);
        QTest::keyClick(c, Qt::Key_Escape);
        QVERIFY(!c->measuring() && c->measuredLine().isNull());
        w.discardChanges();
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
