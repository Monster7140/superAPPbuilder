// Designer (IDE) tests: drives the real main window with simulated mouse/keyboard input.
#include <QtTest>
#include <QTemporaryDir>
#include <QAbstractButton>
#include <QLabel>

#include "codeeditor.h"
#include "codepanel.h"
#include "database.h"
#include "designercanvas.h"
#include "mainwindow.h"
#include "propertyeditor.h"
#include "runtime.h"
#include "scripthost.h"
#include "transpiler.h"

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

    void exampleOpensInDesigner()
    {
        QTemporaryDir tmp;
        QString dir = QStringLiteral(SGAB_TEST_DATA "/../../examples");
        QFile::copy(dir + "/sales_manager.sgab", tmp.filePath("s.sgab"));
        QFile::copy(dir + "/sales_manager.db", tmp.filePath("sales_manager.db"));
        MainWindow w;
        w.show();
        QVERIFY(w.openProject(tmp.filePath("s.sgab")));
        QCOMPARE(w.project().forms.size(), 3);
        QVERIFY(w.checkScripts());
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
};

QTEST_MAIN(TestIde)
#include "test_ide.moc"
