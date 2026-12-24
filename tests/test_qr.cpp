// QR codes: making and reading them in every look, the two widgets, data binding and the qr script object.
#include <QtTest>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QTemporaryDir>
#include "codeconverter.h"
#include "database.h"
#include "databinder.h"
#include "datagrid.h"
#include "project.h"
#include "pythonbridge.h"
#include "qrwidgets.h"
#include "runtime.h"
#include "scripthost.h"
#include "widgetfactory.h"
#include "widgetregistry.h"
#ifndef SGAB_NO_LLM
#include "facedialog.h"
#endif

namespace {

// What a camera sees: the code turned, seen a little from the side, on a busy grey background, unevenly lit and noisy
QImage scene(const QImage &code, double turn, double side, bool shadow, uint seed)
{
    const int W = 800, H = 600;
    quint32 r = seed * 2654435761u + 1;
    const auto rnd = [&r](int n) { r = r * 1664525u + 1013904223u; return int((r >> 8) % quint32(n)); };
    QImage i(W, H, QImage::Format_RGB32);
    i.fill(QColor(140, 135, 125));
    QPainter p(&i);
    for (int k = 0; k < 40; ++k) p.fillRect(rnd(W), rnd(H), rnd(70), rnd(40), QColor(rnd(255), rnd(255), rnd(255)));
    const double s = side;
    const QTransform t = QTransform().translate(W / 2, H / 2).rotate(turn);
    QPolygonF to, from;
    to << QPointF(-s / 2, -s / 2) << QPointF(s / 2, -s / 2 + s * 0.04) << QPointF(s / 2, s / 2 - s * 0.04) << QPointF(-s / 2, s / 2);
    from << QPointF(0, 0) << QPointF(code.width(), 0) << QPointF(code.width(), code.height()) << QPointF(0, code.height());
    QTransform q;
    QTransform::quadToQuad(from, t.map(to), q);
    p.setRenderHints(QPainter::SmoothPixmapTransform | QPainter::Antialiasing);
    p.setTransform(q);
    p.drawImage(0, 0, code);
    p.end();
    for (int y = 0; y < H; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(i.scanLine(y));
        for (int x = 0; x < W; ++x) {
            const double light = shadow ? 0.45 + 0.55 * x / W : 1.0;
            const int noise = rnd(13) - 6;
            line[x] = qRgb(qBound(0, int(qRed(line[x]) * light * 0.85 + 20) + noise, 255), qBound(0, int(qGreen(line[x]) * light * 0.82 + 20) + noise, 255),
                           qBound(0, int(qBlue(line[x]) * light * 0.75 + 20) + noise, 255));
        }
    }
    return i;
}

Qr::Style look(const QString &mode, const QString &shape = QStringLiteral("square"), const QString &code = QString(), const QString &back = QString())
{
    QVariantMap o;
    o["colorMode"] = mode;
    o["shape"] = shape;
    if (!code.isEmpty()) o["codeColor"] = code;
    if (!back.isEmpty()) o["backColor"] = back;
    return QrTools::styleFrom(o);
}

WidgetItem item(const QString &type, const QString &name, const QRect &g, const QVariantMap &props = QVariantMap())
{
    WidgetItem w;
    w.id = name;
    w.type = type;
    w.name = name;
    w.geometry = g;
    w.props = props;
    return w;
}

QVariantMap props(const char *k1, const QVariant &v1, const char *k2 = 0, const QVariant &v2 = QVariant(), const char *k3 = 0, const QVariant &v3 = QVariant())
{
    QVariantMap m;
    m[k1] = v1;
    if (k2) m[k2] = v2;
    if (k3) m[k3] = v3;
    return m;
}

QString errorsOf(AppRuntime *rt)
{
    QStringList l;
    foreach (const QString &s, rt->outputLog()) if (s.startsWith(QLatin1String("ERROR"))) l << s;
    return l.join("\n");
}

#ifndef SGAB_NO_LLM
class FakeCamera : public Face::PictureSource {
public:
    QStringList cameras() const override { return QStringList() << "Fake"; }
    void start(int) override { on = true; ++starts; }
    void stop() override { on = false; }
    void send(const QImage &i) { if (on) emit picture(i); }
    void fail(const QString &t) { emit problem(t); }
    bool on = false;
    int starts = 0;
};
#endif

} // namespace

class TestQr : public QObject {
    Q_OBJECT
private slots:
    void readsWhatItMakes_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QString>("shape");
        QTest::addColumn<QString>("code");
        QTest::addColumn<QString>("back");
        foreach (const QString &shape, QStringList() << "square" << "rounded" << "dots") {
            QTest::newRow(qPrintable("black and white " + shape)) << "blackWhite" << shape << "" << "";
            QTest::newRow(qPrintable("blue " + shape)) << "color" << shape << "#1E3A8A" << "";
            QTest::newRow(qPrintable("red on yellow " + shape)) << "color" << shape << "#B91C1C" << "#FDE68A";
            QTest::newRow(qPrintable("layers " + shape)) << "layers" << shape << "" << "";
        }
        QTest::newRow("light on dark") << "color" << "square" << "#FDE68A" << "#1E3A8A";
        QTest::newRow("red on green, same brightness") << "color" << "square" << "#D03030" << "#30A030";
    }
    void readsWhatItMakes()
    {
        QFETCH(QString, mode);
        QFETCH(QString, shape);
        QFETCH(QString, code);
        QFETCH(QString, back);
        const Qr::Style s = look(mode, shape, code, back);
        QStringList texts;
        texts << "7" << "SKU-1042" << QString::fromUtf8("https://example.com/p?id=1042&n=Müller 한국어 😀") << "two\nlines; \"quoted\"" << QString("Item 4711; ").repeated(30);
        foreach (const QString &t, texts) {
            QString why;
            const QImage i = Qr::image(t, s, 600, &why);
            QVERIFY2(!i.isNull(), qPrintable(why));
            const QVector<Qr::Found> f = Qr::read(i);
            QCOMPARE(f.size(), 1);
            QCOMPARE(f.first().text, t);
            QCOMPARE(f.first().layered, mode == "layers");
            QCOMPARE(f.first().corners.size(), 4);
        }
        // the way a camera sees it: turned, from the side, with a shadow
        const QImage i = Qr::image(texts.at(2), s, 600);
        for (int k = 0; k < 4; ++k) {
            const QImage c = scene(i, 11 + 97 * k, 420, k % 2, k + 1);
            QCOMPARE(Qr::read(c, false).value(0).text, texts.at(2));
            bool live = false;
            for (int turn = 0; turn < 6 && !live; ++turn) live = Qr::readFrame(c, turn).value(0).text == texts.at(2);
            QVERIFY2(live, "not read in six camera pictures");
        }
    }

    void sizes()
    {
        // the largest black and white code holds 2953 bytes, three layers about three times that
        QString why;
        const QString most(2953, 'x');
        QVERIFY(!Qr::encode(most, look("blackWhite"), &why).isNull());
        QVERIFY(Qr::encode(most + 'x', look("blackWhite"), &why).isNull());
        QVERIFY(!why.isEmpty());
        const Qr::Symbol s = Qr::encode(QString(8800, 'x'), look("layers"), &why);
        QCOMPARE(s.layers.size(), 3);
        // the same text needs a much smaller code in layers
        const QString text = QString("0123456789abcdef").repeated(20);
        QVERIFY(Qr::encode(text, look("layers")).size < Qr::encode(text, look("blackWhite")).size - 12);
        QCOMPARE(Qr::read(Qr::image(text, look("layers"), 900)).value(0).text, text);
    }

    void manyCodesAndNone()
    {
        QImage sheet(1000, 700, QImage::Format_RGB32);
        sheet.fill(Qt::white);
        QPainter p(&sheet);
        QStringList want;
        for (int i = 0; i < 6; ++i) {
            want << QString("Box %1").arg(i);
            const QString mode = i % 3 == 0 ? "blackWhite" : i % 3 == 1 ? "color" : "layers";
            p.drawImage(30 + i % 3 * 320, 20 + i / 3 * 340, Qr::image(want.last(), look(mode), 300));
        }
        p.end();
        QStringList got;
        foreach (const Qr::Found &f, Qr::read(sheet)) got << f.text;
        got.sort();
        QCOMPARE(got, want);
        QVERIFY(Qr::read(scene(QImage(4, 4, QImage::Format_RGB32), 0, 4, true, 9)).isEmpty());
        QVERIFY(Qr::read(QImage()).isEmpty());
        QVERIFY(Qr::readFrame(QImage(), 0).isEmpty());
        QVERIFY(Qr::read(QImage(1, 1, QImage::Format_RGB32)).isEmpty());
    }

    void damagedCodes()
    {
        QVariantMap o = props("colorMode", "color", "level", "H");
        QImage i = Qr::image("Still readable", QrTools::styleFrom(o), 600);
        QPainter p(&i);
        p.fillRect(260, 260, 90, 90, Qt::red);
        p.end();
        QCOMPARE(Qr::read(i).value(0).text, QStringLiteral("Still readable"));
        // one layer of three is spoilt: nothing is better than half a text
        const QImage whole = Qr::image("Three layers", look("layers"), 600);
        QImage bad = whole;
        for (int y = 200; y < 500; ++y) for (int x = 200; x < 560; ++x) bad.setPixel(x, y, qRgb(255, qGreen(whole.pixel(x, y)), qBlue(whole.pixel(x, y))));
        QVERIFY(Qr::read(bad).isEmpty());
    }

    void colorAdvice()
    {
        QCOMPARE(Qr::colorProblem(look("blackWhite")), QString());
        QCOMPARE(Qr::colorProblem(look("color", "square", "#1E3A8A")), QString());
        QVERIFY(!Qr::colorProblem(look("color", "square", "#FFE066")).isEmpty());
        QVERIFY(!Qr::colorProblem(look("color", "square", "#FFE066", "#1E3A8A")).isEmpty());
    }

    void savesPictures()
    {
        QTemporaryDir tmp;
        QImage logo(80, 80, QImage::Format_RGB32);
        logo.fill(Qt::red);
        QVERIFY(logo.save(tmp.filePath("logo.png")));
        QVariantMap o = props("colorMode", "color", "logo", tmp.filePath("logo.png"));
        QString why;
        foreach (const QString &f, QStringList() << "a.png" << "a.jpg" << "a.bmp") {
            QVERIFY2(QrTools::save("With a logo", QrTools::styleFrom(o), tmp.filePath(f), 700, &why), qPrintable(why));
            const QImage i = QrTools::loadPicture(tmp.filePath(f), &why);
            QVERIFY(i.width() > 660 && i.width() <= 740);     // whole pixels per square
            QCOMPARE(Qr::read(i).value(0).text, QStringLiteral("With a logo"));
            QCOMPARE(QColor(i.pixel(i.width() / 2, i.width() / 2)).red() > 200 && QColor(i.pixel(i.width() / 2, i.width() / 2)).green() < 60, true);
        }
        QVERIFY2(QrTools::save("PDF", look("layers"), tmp.filePath("a.pdf"), 700, &why), qPrintable(why));
        QFile pdf(tmp.filePath("a.pdf"));
        QVERIFY(pdf.open(QFile::ReadOnly) && pdf.read(4) == "%PDF");
        QVERIFY(!QrTools::save("x", look("color"), tmp.filePath("no/such/folder/a.png"), 700, &why) && !why.isEmpty());
        why.clear();
        QVERIFY(!QrTools::save(QString(), look("color"), tmp.filePath("b.png"), 700, &why) && !why.isEmpty());
        why.clear();
        QVERIFY(QrTools::loadPicture(tmp.filePath("missing.png"), &why).isNull() && !why.isEmpty());
    }

    void codeWidget()
    {
        QrCodeWidget w;
        w.resize(240, 240);
        QVERIFY(!w.problem().isEmpty());
        w.grab();
        w.setText("42");
        w.setFormat("https://shop.example/item/{0}");
        QCOMPARE(w.text(), QStringLiteral("42"));
        foreach (const QString &mode, QStringList() << "blackWhite" << "color" << "layers") {
            w.setStyle(look(mode));
            QCOMPARE(w.problem(), QString());
            QCOMPARE(Qr::read(w.grab().toImage()).value(0).text, QStringLiteral("https://shop.example/item/42"));
        }
        w.setCaption("Item {0}");
        QCOMPARE(Qr::read(w.grab().toImage()).value(0).text, QStringLiteral("https://shop.example/item/42"));
        w.setStyle(look("blackWhite"));
        w.setText(QString(5000, 'x'));
        QVERIFY(!w.problem().isEmpty());
        w.grab();
        QTemporaryDir tmp;
        QString why;
        QVERIFY(!w.save(tmp.filePath("x.png"), &why) && !why.isEmpty());
    }

    void scannerReadsPictures()
    {
        QrScannerWidget w;
        w.resize(320, 320);
        w.setBeep(false);
        QSignalSpy scanned(&w, SIGNAL(scanned(QString))), failed(&w, SIGNAL(failed(QString)));
        QCOMPARE(w.readPicture(Qr::image("one", look("color"))), QStringList("one"));
        QCOMPARE(w.value(), QStringLiteral("one"));
        QCOMPARE(scanned.count(), 1);
        QVERIFY(w.readPicture(QImage(200, 200, QImage::Format_RGB32)).isEmpty());
        QCOMPARE(failed.count(), 1);
        QCOMPARE(w.value(), QString());
        QVERIFY(!w.openPicture("/no/such/file.png"));
        QCOMPARE(failed.count(), 2);
        w.grab();
    }

#ifndef SGAB_NO_LLM
    void scannerUsesTheCamera()
    {
        QrScannerWidget w;
        w.resize(400, 400);
        w.setBeep(false);
        FakeCamera *cam = new FakeCamera;
        w.setSource(cam);
        QSignalSpy scanned(&w, SIGNAL(scanned(QString)));
        w.start();                       // not visible yet: starts with its window
        QVERIFY(!w.isRunning());
        w.show();
        QTRY_VERIFY(w.isRunning() && cam->on);
        const QImage one = scene(Qr::image("one", look("blackWhite")), 8, 360, false, 1), two = scene(Qr::image("two", look("layers")), -15, 380, false, 2);
        // a code that stays in view counts once, however often it is seen
        for (int i = 0; i < 12; ++i) { cam->send(one); QTest::qWait(40); }
        QTRY_COMPARE(scanned.count(), 1);
        QCOMPARE(w.value(), QStringLiteral("one"));
        for (int i = 0; i < 40 && scanned.count() < 2; ++i) { cam->send(two); QTest::qWait(40); }
        QCOMPARE(scanned.count(), 2);
        QCOMPARE(w.value(), QStringLiteral("two"));
        w.grab();
        // hidden: the camera is off; shown again: on
        w.hide();
        QVERIFY(!cam->on);
        w.show();
        QTRY_VERIFY(cam->on);
        // the first code only
        w.setKeepScanning(false);
        for (int i = 0; i < 40 && scanned.count() < 3; ++i) { cam->send(one); QTest::qWait(40); }
        QCOMPARE(scanned.count(), 3);
        QVERIFY(!w.isRunning() && !cam->on);
        // an error of the camera is told and ends the scan
        QSignalSpy failed(&w, SIGNAL(failed(QString)));
        w.start();
        cam->fail("unplugged");
        QCOMPARE(failed.count(), 1);
        QVERIFY(!w.isRunning());
        w.setAllowCamera(false);
        w.start();
        QVERIFY(!w.isRunning());
    }

    void scannerMayGoAwayWhileScanning()
    {
        QrScannerWidget *w = new QrScannerWidget;
        w->setBeep(false);
        w->setSource(new FakeCamera);
        connect(w, &QrScannerWidget::scanned, w, [w](const QString &) { delete w; });
        QPointer<QrScannerWidget> p(w);
        w->readPicture(Qr::image("bye", look("color")));
        QVERIFY(!p);
    }
#endif

    void boundToData()
    {
        QTemporaryDir tmp;
        Project p;
        FormModel f;
        f.name = "Main";
        f.widgets << item("QrCode", "qrField", QRect(0, 0, 200, 200), props("bindTable", "Items", "bindColumn", "Code", "format", "ID:{0}"))
                  << item("QrCode", "qrCount", QRect(210, 0, 200, 200), props("bindQuery", "SELECT COUNT(*) FROM Items", "colorMode", "layers"))
                  << item("QrScanner", "scanField", QRect(420, 0, 300, 300), props("bindTable", "Items", "bindColumn", "Code", "beep", false))
                  << item("QrScanner", "scanText", QRect(420, 310, 300, 200), props("target", "txt", "beep", false))
                  << item("QrScanner", "scanGrid", QRect(730, 310, 300, 200), props("target", "grid", "beep", false))
                  << item("QrScanner", "scanWrong", QRect(730, 0, 300, 200), props("target", "nothing", "beep", false))
                  << item("LineEdit", "txt", QRect(0, 210, 200, 30)) << item("DataGrid", "grid", QRect(0, 250, 400, 200), props("bindTable", "Items"));
        p.forms << f;
        AppRuntime rt(p);
        rt.setHeadless(true);
        {
            Database db;
            QVERIFY(db.open(tmp.filePath("a.db")));
            QString err;
            db.exec("CREATE TABLE Items (_id INTEGER PRIMARY KEY AUTOINCREMENT, Name TEXT, Code TEXT)");
            db.exec("INSERT INTO Items (Name, Code) VALUES ('Drill', 'A1'), ('Saw', 'B2'), ('Nail', 'C3')");
        }
        QString err;
        QVERIFY2(rt.start(&err, tmp.filePath("a.db")), qPrintable(err));
        QrCodeWidget *q = qobject_cast<QrCodeWidget *>(rt.widget("qrField")), *n = qobject_cast<QrCodeWidget *>(rt.widget("qrCount"));
        QCOMPARE(q->encodedText(), QStringLiteral("ID:A1"));
        rt.binder()->setCurrentRow("Items", 1);
        QCOMPARE(q->encodedText(), QStringLiteral("ID:B2"));
        QCOMPARE(n->text(), QStringLiteral("3"));
        QCOMPARE(Qr::read(n->image()).value(0).text, QStringLiteral("3"));
        // a look changed by code keeps the value
        QVERIFY(rt.setWidgetProperty("qrField", "colorMode", "color"));
        QCOMPARE(q->encodedText(), QStringLiteral("ID:B2"));

        qobject_cast<QrScannerWidget *>(rt.widget("scanField"))->readPicture(Qr::image("NEW-7", look("color")));
        QCOMPARE(rt.database()->scalar("SELECT Code FROM Items WHERE Name = 'Saw'").toString(), QStringLiteral("NEW-7"));
        QCOMPARE(q->encodedText(), QStringLiteral("ID:NEW-7"));
        qobject_cast<QrScannerWidget *>(rt.widget("scanText"))->readPicture(Qr::image("typed", look("layers")));
        QCOMPARE(qobject_cast<QLineEdit *>(rt.widget("txt"))->text(), QStringLiteral("typed"));
        qobject_cast<QrScannerWidget *>(rt.widget("scanGrid"))->readPicture(Qr::image("C3", look("blackWhite")));
        QCOMPARE(rt.binder()->currentRecord("Items").value("Name").toString(), QStringLiteral("Nail"));
        QCOMPARE(q->encodedText(), QStringLiteral("ID:C3"));
        QCOMPARE(errorsOf(&rt), QString());
        qobject_cast<QrScannerWidget *>(rt.widget("scanWrong"))->readPicture(Qr::image("C3", look("blackWhite")));
        QVERIFY(errorsOf(&rt).contains("nothing"));
    }

    void scripts_data()
    {
        QTest::addColumn<QString>("language");
        foreach (const QString &l, QStringList() << "javascript" << "python" << "vba" << "csharp" << "java" << "cpp" << "r") QTest::newRow(qPrintable(l)) << l;
    }
    void scripts()
    {
        QFETCH(QString, language);
        if (language == QLatin1String("python") && !PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        const QString js =
            "function btnGo_clicked() {\n"
            "    var folder = txtFolder.text;\n"
            "    qr.save('Hello', folder + '/bw.png');\n"
            "    qr.save('Colour', folder + '/color.png', 'color');\n"
            "    qr.save('Layers', folder + '/layers.png', 'layers');\n"
            "    lbl1.text = qr.read(folder + '/bw.png') + qr.read(folder + '/color.png') + qr.read(folder + '/layers.png');\n"
            "    lbl2.text = 'n' + qr.readAll(folder + '/bw.png').length + qr.read(folder + '/none.png') + qr.scan('Scan');\n"
            "    qr1.text = 'From code';\n"
            "    qr1.save(folder + '/widget.png');\n"
            "    scan1.load(folder + '/widget.png');\n"
            "}\n"
            "function scan1_scanned(text) {\n"
            "    lbl3.text = 'got ' + text + ' ' + scan1.value;\n"
            "}\n";
        const QStringList names = QStringList() << "btnGo" << "txtFolder" << "lbl1" << "lbl2" << "lbl3" << "qr1" << "scan1";
        const CodeConverter::Result r = CodeConverter::convert(js, "javascript", language, names, "Main");
        QVERIFY2(r.ok && !r.code.contains("TODO"), qPrintable(r.error + r.code));
        Project p;
        FormModel f;
        f.name = "Main";
        f.widgets << item("Button", "btnGo", QRect(0, 0, 100, 30)) << item("LineEdit", "txtFolder", QRect(0, 40, 100, 30)) << item("Label", "lbl1", QRect(0, 80, 100, 30))
                  << item("Label", "lbl2", QRect(0, 120, 100, 30)) << item("Label", "lbl3", QRect(0, 160, 100, 30)) << item("QrCode", "qr1", QRect(200, 0, 200, 200))
                  << item("QrScanner", "scan1", QRect(200, 210, 300, 300), props("beep", false));
        p.forms << f;
        ScriptModule m;
        m.name = "Main";
        m.language = language;
        m.code = r.code;
        p.scripts << m;
        QTemporaryDir tmp;
        AppRuntime rt(p);
        rt.setHeadless(true);
        QString err;
        QVERIFY2(rt.start(&err, tmp.filePath("a.db")), qPrintable(err));
        QVERIFY(rt.scripts()->waitForPython(20000));
        qobject_cast<QLineEdit *>(rt.widget("txtFolder"))->setText(tmp.path());
        rt.queueAnswer("scanned");
        qobject_cast<QPushButton *>(rt.widget("btnGo"))->click();
        QVERIFY(rt.scripts()->waitForPython(20000));
        const QString log = rt.outputLog().join("\n") + "\n" + r.code;
        QVERIFY2(qobject_cast<QLabel *>(rt.widget("lbl1"))->text() == "HelloColourLayers", qPrintable(qobject_cast<QLabel *>(rt.widget("lbl1"))->text() + log));
        QVERIFY2(qobject_cast<QLabel *>(rt.widget("lbl2"))->text() == "n1scanned", qPrintable(qobject_cast<QLabel *>(rt.widget("lbl2"))->text() + log));
        QVERIFY2(qobject_cast<QLabel *>(rt.widget("lbl3"))->text() == "got From code From code", qPrintable(qobject_cast<QLabel *>(rt.widget("lbl3"))->text() + log));
        QVERIFY2(errorsOf(&rt).isEmpty(), qPrintable(log));
    }
};

QTEST_MAIN(TestQr)
#include "test_qr.moc"
