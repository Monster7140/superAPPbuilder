#include "mainwindow.h"
#include "auth.h"
#include "loginwidgets.h"
#ifndef SGAB_NO_LLM
#include "facedialog.h"
#include <QPainterPath>
#endif
#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include "aidesignerdialog.h"
#include "appdesigner.h"
#include "scripthost.h"
#include "layoutcodepanel.h"
#include "sheetbuilderdialog.h"
#include "sheetbuilder.h"
#include <QJsonDocument>
#include <QFile>
#include "codepanel.h"
#include "codeeditor.h"
#include "database.h"
#include "datapanel.h"
#include "designercanvas.h"
#include "exportexedialog.h"
#include "importdialog.h"
#include "importer.h"
#include "report.h"
#include "aiassistant.h"
#include "aipanel.h"
#include "theme.h"
#include "runtime.h"

#include <QApplication>
#include <QAbstractButton>
#include <QComboBox>
#include <QLineEdit>
#include <QSpinBox>
#include <QDir>
#include <QFontDatabase>
#include <QDockWidget>
#include <QListWidget>
#include <QScrollBar>
#include <QTreeWidget>
#include <QFileInfo>
#include <QSplitter>
#include <QStyleFactory>
#include <QTabWidget>
#include <QTextStream>
#include <QTimer>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QPainter>
#include <QTextBlock>

#ifndef SGAB_VERSION
#define SGAB_VERSION "1.0.0"
#endif

static void usage()
{
    QTextStream(stdout) << "Super GUI App Builder " << SGAB_VERSION << "\n"
                        << "Usage:\n"
                        << "  SuperGUIAppBuilder [project.sgab]            open the designer\n"
                        << "  SuperGUIAppBuilder --run project.sgab        run an app without the designer\n"
                        << "  SuperGUIAppBuilder --import-excel book.xlsx data.db [--append]   import every sheet into SQLite\n"
                        << "  SuperGUIAppBuilder --build-sheet data.db sheet.json   build a custom sheet from a JSON definition\n"
                        << "  SuperGUIAppBuilder --export-exe project.sgab out[.exe] [--folder]\n"
                        << "                       export a stand-alone app as one file (or a folder with --folder)\n"
                        << "                       --with-ai adds the offline AI assistant in a hidden \"ai\" folder next to it\n"
                        << "  SuperGUIAppBuilder --add-user app.sgab|data.db user password [role] [full name]\n"
                        << "                       add a sign-in account (password stored as a salted PBKDF2 hash)\n"
                        << "  SuperGUIAppBuilder --screenshots dir [project.sgab] [--theme light|dark] [--no-ai-model]\n"
                        << "                       save documentation screenshots\n"
                        << "  --theme light|dark|system   start in this theme (default: the last choice, View > Theme)\n"
                        << "  SuperGUIAppBuilder --ai-ask project.sgab|data.db [question ...]\n"
                        << "  SuperGUIAppBuilder --ai-design project.sgab [--require-model] request [request|--new ...]\n"
                        << "                       design forms with the AI app designer (JSON lines)\n"
                        << "  SuperGUIAppBuilder --ai-dataset project.sgab|data.db requests.jsonl\n"
                        << "                       prompts of the specialized AI models (training data, JSON lines)\n"
                        << "                       check the offline AI assistant on this PC and answer questions (JSON lines)\n";
}

static void save(const QImage &img, const QString &dir, const QString &name)
{
    QString path = QDir(dir).filePath(name);
    if (img.save(path)) QTextStream(stdout) << "saved " << path << "\n";
    else QTextStream(stderr) << "could not save " << path << "\n";
}

// Produces the screenshots used in the README (also a smoke test of the whole UI).
static bool g_skipAiModel = false;   // --no-ai-model: screenshots without asking the real AI model

#ifndef SGAB_NO_LLM
// The windows of face and fingerprint sign-in, with a drawn person in place of a camera picture.
static void faceScreenshots(QWidget *parent, const QString &dir)
{
    struct NoCamera : Face::PictureSource { void start(int) override {} void stop() override {} };
    QImage pic(640, 480, QImage::Format_RGB32);
    {
        QPainter p(&pic);
        p.setRenderHint(QPainter::Antialiasing);
        QLinearGradient wall(0, 0, 640, 480);
        wall.setColorAt(0, QColor("#CBD5E1"));
        wall.setColorAt(1, QColor("#94A3B8"));
        p.fillRect(pic.rect(), wall);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#334155"));
        p.drawRoundedRect(QRectF(150, 400, 340, 200), 90, 90);
        p.setBrush(QColor("#D9A27E"));
        p.drawRoundedRect(QRectF(280, 330, 80, 110), 30, 30);
        p.setBrush(QColor("#3F2A1D"));
        p.drawEllipse(QRectF(208, 62, 224, 250));
        p.setBrush(QColor("#E8B793"));
        p.drawEllipse(QRectF(225, 100, 190, 260));
        p.setBrush(QColor("#1E293B"));
        p.drawEllipse(QRectF(268, 208, 20, 20));
        p.drawEllipse(QRectF(352, 208, 20, 20));
        p.setPen(QPen(QColor("#B97F5C"), 5, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(306, 235, 28, 32), 190 * 16, 160 * 16);
        p.setPen(QPen(QColor("#9F4A3C"), 6, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(282, 262, 76, 46), 200 * 16, 140 * 16);
    }
    Face::FaceDialog d(Face::Session(Face::Session::SignIn, QList<Face::Person>()), QStringLiteral("Sales Manager"), parent, new NoCamera);
    Face::State s;
    s.step = Face::State::TurnLeft;
    s.instruction = QStringLiteral("Slowly turn your head to your left");
    s.progress = 40;
    d.showPicture(pic);
    d.showState(s);
    d.show();
    QApplication::processEvents();
    save(d.grab().toImage(), dir, QStringLiteral("face_sign_in.png"));
    d.hide();

    SignInKeysDialog::Handlers h;
    h.confirm = [](const QString &, QString *) { return true; };
    h.isSetUp = [](Auth::KeyKind k) { return k == Auth::FaceKey; };
    h.problem = [](Auth::KeyKind) { return QString(); };
    h.setUp = [](Auth::KeyKind, QWidget *, QString *) { return true; };
    h.remove = [](Auth::KeyKind) {};
    SignInKeysDialog k(parent, QStringLiteral("Sam Lee"), QList<Auth::KeyKind>() << Auth::FaceKey << Auth::FingerprintKey, h);
    k.show();
    QApplication::processEvents();
    save(k.grab().toImage(), dir, QStringLiteral("face_fingerprint_setup.png"));
    k.hide();
}
#endif

// Sign-in: the secure example next to the project (sales_manager_secure.sgab): the login form in the
// designer, the locked app, a refused password, the signed-in app with the user menu, the Users form.
static void loginScreenshots(MainWindow &w, const QString &dir, const QString &projectPath)
{
    if (projectPath.isEmpty()) return;
    const QString secure = QFileInfo(projectPath).absoluteDir().filePath(QStringLiteral("sales_manager_secure.sgab"));
    if (!QFileInfo::exists(secure)) return;
    w.discardChanges();
    if (!w.openProject(secure)) return;
    w.mainTabs()->setCurrentIndex(0);
    w.showFormTab(QStringLiteral("Login"));
    if (DesignerCanvas *c = w.currentCanvas()) {
        FormModel *f = c->form();
        for (int i = 0; f && i < f->widgets.size(); ++i)
            if (f->widgets.at(i).type == QLatin1String("LoginPanel")) { c->setSelection(QStringList() << f->widgets.at(i).id); break; }
        c->verticalScrollBar()->setValue(0);
    }
    QApplication::processEvents();
    save(w.grab().toImage(), dir, QStringLiteral("designer_login.png"));
    RuntimeWindow *rw = w.runApp();
    if (!rw) return;
    rw->resize(1240, 860);
    AppRuntime *rt = rw->runtime();
    QApplication::processEvents();
    save(rw->grab().toImage(), dir, QStringLiteral("login_screen.png"));
    if (LoginPanel *lp = rw->findChild<LoginPanel *>()) {
        QLineEdit *u = lp->findChild<QLineEdit *>(QStringLiteral("loginUser"));
        QLineEdit *p = lp->findChild<QLineEdit *>(QStringLiteral("loginPassword"));
        QPushButton *b = lp->findChild<QPushButton *>(QStringLiteral("loginButton"));
#ifndef SGAB_NO_LLM
        lp->setMode(LoginPanel::SignUp);
        QApplication::processEvents();
        save(rw->grab().toImage(), dir, QStringLiteral("sign_up.png"));
        lp->setMode(LoginPanel::SignIn);
        faceScreenshots(rw, dir);
#endif
        if (u && p && b) {
            u->setText(QStringLiteral("demo"));
            p->setText(QStringLiteral("not-my-password"));
            b->click();
            QApplication::processEvents();
            save(rw->grab().toImage(), dir, QStringLiteral("login_failed.png"));
            p->setText(QStringLiteral("Demo-2024!"));
            b->click();
            QApplication::processEvents();
            save(rw->grab().toImage(), dir, QStringLiteral("signed_in.png"));
        }
    }
    QString err;
    if (rt->login(QStringLiteral("admin"), QStringLiteral("Admin-2024!"), &err)) {
        rt->showForm(QStringLiteral("Users"));
        QApplication::processEvents();
        save(rw->grab().toImage(), dir, QStringLiteral("users_admin.png"));
        rt->logout();
    }
    rw->close();
    w.discardChanges();
}

// Typing into the code editor for the screenshots of suggestions and snippets.
static void sendKey(QWidget *target, int key, Qt::KeyboardModifiers mods = Qt::NoModifier, const QString &text = QString())
{
    // an open suggestion list gets the keys first, as with a real keyboard
    if (QApplication::activePopupWidget()) target = QApplication::activePopupWidget();
    QKeyEvent press(QEvent::KeyPress, key, mods, text);
    QApplication::sendEvent(target, &press);
    QKeyEvent release(QEvent::KeyRelease, key, mods, text);
    QApplication::sendEvent(target, &release);
    QApplication::processEvents();
}

static void typeText(QWidget *target, const QString &text)
{
    foreach (QChar c, text) {
        int key = c.toUpper().unicode();
        if (c == '.') key = Qt::Key_Period;
        else if (c == ' ') key = Qt::Key_Space;
        else if (c == '(') key = Qt::Key_ParenLeft;
        else if (c == '\'') key = Qt::Key_Apostrophe;
        else if (c == '"') key = Qt::Key_QuoteDbl;
        else if (c == ',') key = Qt::Key_Comma;
        else if (c == '_') key = Qt::Key_Underscore;
        // keys go where they would at the keyboard: the suggestion list forwards them to the editor
        sendKey(target, key, c.isUpper() ? Qt::ShiftModifier : Qt::NoModifier, QString(c));
    }
}

// A window grab that also shows the floating suggestion list, its documentation and tooltips.
static QImage grabWithPopups(QWidget *base)
{
    QImage img = base->grab().toImage();
    QPainter p(&img);
    const QPoint origin = base->mapToGlobal(QPoint(0, 0));
    foreach (QWidget *t, QApplication::topLevelWidgets()) {
        if (!t->isVisible() || t == base || t->window() == base) continue;
        if (!(t->windowFlags() & (Qt::Popup | Qt::ToolTip))) continue;
        const QPoint at = t->mapToGlobal(QPoint(0, 0)) - origin;
        p.drawPixmap(at, t->grab());
    }
    return img;
}

static void codeEditorScreenshots(MainWindow &w, const QString &dir)
{
    CodePanel *cp = w.codePanel();
    CodeEditor *ed = cp->editor();
    w.setDesignSplit(250, 600);
    cp->setSnippetPanelVisible(true);
    struct Demo { const char *module; const char *suffix; };
    const Demo demos[] = { { "Main", "" }, { "TopProducts", "_python" }, { "DataQuality", "_vba" }, { "Targets", "_csharp" }, { "Editor", "_java" }, { "Insights", "_cpp" }, { "Statistics", "_r" } };
    for (unsigned i = 0; i < sizeof(demos) / sizeof(demos[0]); ++i) {
        const QString module = QLatin1String(demos[i].module);
        bool exists = false;
        foreach (const ScriptModule &m, w.project().scripts) if (m.name == module) exists = true;
        if (!exists) continue;
        cp->selectModule(module);
        const QString original = ed->toPlainText();
        QTextCursor c = ed->textCursor();
        c.movePosition(QTextCursor::End);
        ed->setTextCursor(c);
        ed->setFocus();
        sendKey(ed, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
        sendKey(ed, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
        ed->centerCursor();
        // suggestions for an API object with its documentation
        typeText(ed, ed->language() == QLatin1String("r") ? QStringLiteral("db$q") : QStringLiteral("db.q"));
        QApplication::processEvents();
        save(grabWithPopups(&w), dir, QStringLiteral("code_suggest%1.png").arg(QLatin1String(demos[i].suffix)));
        sendKey(ed, Qt::Key_Escape);
        ed->setPlainText(original);
        c = ed->textCursor();
        c.movePosition(QTextCursor::End);
        ed->setTextCursor(c);
        sendKey(ed, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
        sendKey(ed, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
        // a snippet: prefix + Tab, then the fields are filled in with Tab
        typeText(ed, QStringLiteral("dbq"));
        sendKey(ed, Qt::Key_Tab, Qt::NoModifier, QStringLiteral("\t"));
        typeText(ed, QStringLiteral("Sales"));
        sendKey(ed, Qt::Key_Tab, Qt::NoModifier, QStringLiteral("\t"));
        ed->centerCursor();
        QApplication::processEvents();
        save(grabWithPopups(&w), dir, QStringLiteral("code_snippet%1.png").arg(QLatin1String(demos[i].suffix)));
        ed->leaveSnippet();
        ed->setPlainText(original);
        cp->commit();
    }
    // widget members: the data grid of the dashboard
    cp->selectModule(QStringLiteral("Main"));
    {
        const QString original = ed->toPlainText();
        QTextCursor c = ed->textCursor();
        c.movePosition(QTextCursor::End);
        ed->setTextCursor(c);
        ed->setFocus();
        sendKey(ed, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
        typeText(ed, QStringLiteral("gridSales.set"));
        ed->centerCursor();
        QApplication::processEvents();
        save(grabWithPopups(&w), dir, QStringLiteral("code_widget_members.png"));
        sendKey(ed, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
        QApplication::processEvents();
        save(grabWithPopups(&w), dir, QStringLiteral("code_parameter_info.png"));
        ed->leaveSnippet();
        // Ctrl+J: every snippet
        ed->setPlainText(original);
        c = ed->textCursor();
        c.movePosition(QTextCursor::End);
        ed->setTextCursor(c);
        sendKey(ed, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
        ed->centerCursor();
        sendKey(ed, Qt::Key_J, Qt::ControlModifier);
        save(grabWithPopups(&w), dir, QStringLiteral("code_snippet_list.png"));
        sendKey(ed, Qt::Key_Escape);
        ed->setPlainText(original);
        // find and fold
        ed->foldAll();
        if (ed->isFolded(2)) ed->toggleFold(2);
        ed->moveCursor(QTextCursor::Start);
        ed->showFind(false);
        typeText(QApplication::focusWidget(), QStringLiteral("db"));
        QApplication::processEvents();
        save(grabWithPopups(&w), dir, QStringLiteral("code_find_fold.png"));
        ed->hideFind();
        ed->unfoldAll();
        ed->setPlainText(original);
        cp->commit();
    }
    w.setDesignSplit(560, 300);
}

static int screenshots(MainWindow &w, const QString &dir, const QString &projectPath)
{
    QDir().mkpath(dir);
    w.resize(1680, 1000);
    w.show();
    w.resetLayout();
    if (!projectPath.isEmpty() && !w.openProject(projectPath)) return 2;
    QApplication::processEvents();
    w.mainTabs()->setCurrentIndex(0);
    if (DesignerCanvas *c = w.currentCanvas()) {
        FormModel *f = c->form();
        if (f && !f->widgets.isEmpty()) {
            for (int i = 0; i < f->widgets.size(); ++i)
                if (f->widgets.at(i).type == QLatin1String("KpiCard")) { c->setSelection(QStringList() << f->widgets.at(i).id); break; }
        }
    }
    QApplication::processEvents();
    save(w.grab().toImage(), dir, QStringLiteral("designer.png"));

    // rulers in centimeters, guide lines and a measured distance
    if (DesignerCanvas *c = w.currentCanvas()) {
        const RulerUnit::Unit unit = c->rulerUnit();
        const bool rulers = c->rulersVisible();
        const QList<int> gx = c->form()->guidesX, gy = c->form()->guidesY;
        const QStringList sel = c->selection();
        c->setRulersVisible(true);
        c->setRulerUnit(RulerUnit::Centimeters);
        c->form()->guidesX = QList<int>() << 24 << 304;
        c->form()->guidesY = QList<int>() << 84;
        w.setDesignSplit(900, 0);
        QApplication::processEvents();
        save(w.grab().toImage(), dir, QStringLiteral("rulers.png"));
        c->setMeasuring(true);
        QWidget *surface = c->widget()->childAt(c->widget()->rect().topLeft() + QPoint(40, 40));
        while (surface && surface->parentWidget() != c->widget()) surface = surface->parentWidget();
        if (surface) {
            const QPoint from(284, 176), to(584, 350);
            QMouseEvent press(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QMouseEvent move(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QMouseEvent release(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(surface, &press);
            QApplication::sendEvent(surface, &move);
            QApplication::sendEvent(surface, &release);
        }
        QApplication::processEvents();
        save(w.grab().toImage(), dir, QStringLiteral("rulers_measure.png"));
        c->setMeasuring(false);
        c->form()->guidesX = gx;
        c->form()->guidesY = gy;
        c->setRulerUnit(unit);
        c->setRulersVisible(rulers);
        c->setSelection(sel);
        w.setDesignSplit(560, 300);
        QApplication::processEvents();
    }

    // the modern widgets: the Team form in the designer, the palette showing the Display and Navigation widgets
    if (DesignerCanvas *tc = w.canvas(QStringLiteral("Team"))) {
        w.showFormTab(QStringLiteral("Team"));
        FormModel *f = tc->form();
        if (FormModel *tf = f) {
            for (int i = 0; i < tf->widgets.size(); ++i)
                if (tf->widgets.at(i).name == QLatin1String("listReps")) { tc->setSelection(QStringList() << tf->widgets.at(i).id); break; }
        }
        if (QTreeWidget *pal = w.findChild<QTreeWidget *>(QStringLiteral("palette"))) {
            for (int i = 0; i < pal->topLevelItemCount(); ++i)
                if (pal->topLevelItem(i)->data(0, Qt::UserRole + 1).toString() == QLatin1String("Display")) {
                    pal->scrollToItem(pal->topLevelItem(i), QAbstractItemView::PositionAtTop);
                    break;
                }
        }
        QList<QDockWidget *> bottom;
        foreach (const QString &n, QStringList() << "dockOutput" << "dockImmediate")
            if (QDockWidget *d = w.findChild<QDockWidget *>(n)) if (d->isVisible()) { bottom << d; d->hide(); }
        w.setDesignSplit(900, 0);      // the whole form: output and code panel folded away
        QApplication::processEvents();
        tc->verticalScrollBar()->setValue(0);
        tc->horizontalScrollBar()->setValue(0);
        QApplication::processEvents();
        save(w.grab().toImage(), dir, QStringLiteral("designer_team.png"));
        save(tc->grabForm(), dir, QStringLiteral("team_form.png"));
        if (QTreeWidget *pal = w.findChild<QTreeWidget *>(QStringLiteral("palette"))) pal->scrollToTop();
        w.showFormTab(QStringLiteral("Dashboard"));
        if (DesignerCanvas *c = w.currentCanvas()) c->setSelection(QStringList());
        w.setDesignSplit(560, 300);
        foreach (QDockWidget *d, bottom) d->show();
    }

    // code panel focused on a handler
    w.codePanel()->selectModule(w.project().scripts.isEmpty() ? QString() : w.project().scripts.first().name);
    QApplication::processEvents();
    save(w.codePanel()->grab().toImage(), dir, QStringLiteral("code_panel.png"));

    // one screenshot per language module (code-heavy layout)
    w.setDesignSplit(250, 600);
    foreach (const ScriptModule &m, w.project().scripts) {
        w.codePanel()->selectModule(m.name);
        QApplication::processEvents();
        save(w.codePanel()->grab().toImage(), dir, QStringLiteral("code_%1.png").arg(m.language));
    }

    codeEditorScreenshots(w, dir);

    w.codePanel()->selectModule(QStringLiteral("DataQuality"));
    QApplication::processEvents();
    save(w.grab().toImage(), dir, QStringLiteral("designer_code.png"));
    w.setDesignSplit(560, 300);
    w.mainTabs()->setCurrentIndex(1);
    QApplication::processEvents();
    save(w.grab().toImage(), dir, QStringLiteral("data.png"));
    QTabWidget *dt = w.dataPanel()->findChild<QTabWidget *>();
    if (dt) {
        dt->setCurrentIndex(2);   // analysis
        QApplication::processEvents();
        save(w.dataPanel()->grab().toImage(), dir, QStringLiteral("analysis.png"));
        dt->setCurrentIndex(0);
    }
    w.mainTabs()->setCurrentIndex(0);

    if (DesignerCanvas *c = w.currentCanvas()) save(c->grabForm(), dir, QStringLiteral("form_preview.png"));

    // two-way layout code: the form as code next to the designer
    w.setDesignSplit(520, 420);
    w.codeTabs()->setCurrentWidget(w.layoutCodePanel());
    QApplication::processEvents();
    save(w.grab().toImage(), dir, QStringLiteral("layout_code.png"));
    w.codeTabs()->setCurrentWidget(w.codePanel());
    w.setDesignSplit(560, 300);

    // VBA macro code next to the sheet form, and the Macros window (Alt+F8)
    if (w.canvas(QStringLiteral("Sheets"))) {
        w.showFormTab(QStringLiteral("Sheets"));
        w.setDesignSplit(470, 470);
        w.showMacroCode(QString(), QStringLiteral("MarkTargets"));
        QApplication::processEvents();
        save(w.grab().toImage(), dir, QStringLiteral("macro_code.png"));
        QDialog *md = w.buildMacrosDialog();
        md->show();
        QApplication::processEvents();
        save(md->grab().toImage(), dir, QStringLiteral("macros_dialog.png"));
        delete md;
        w.showFormTab(QStringLiteral("Dashboard"));
        w.setDesignSplit(560, 300);
    }

    // custom sheet designer
    {
        SheetBuilderDialog d(w.database(), &w, QStringLiteral("RegionSummary"));
        d.resize(1280, 760);
        d.show();
        d.preview();
        QApplication::processEvents();
        save(d.grab().toImage(), dir, QStringLiteral("sheet_builder.png"));
        d.close();
    }
    // import options for irregular sheets
    {
        ImportDialog d(w.database(), &w);
        QString book = QFileInfo(projectPath).absoluteDir().filePath(QStringLiteral("sales_data.xlsx"));
        if (QFileInfo::exists(book)) d.addFiles(QStringList() << book);
        d.resize(1100, 720);
        d.show();
        QApplication::processEvents();
        save(d.grab().toImage(), dir, QStringLiteral("import_options.png"));
        d.close();
    }

    RuntimeWindow *rw = w.runApp();
    if (rw) {
        rw->runtime()->setHeadless(true);   // a message box would wait for a click that never comes
        rw->resize(1240, 860);
        QApplication::processEvents();
        save(rw->grab().toImage(), dir, QStringLiteral("running_app.png"));
        // the Team form: click a person in the card list, the cards follow
        if (rw->runtime()->formNames().contains(QStringLiteral("Team"))) {
            rw->runtime()->showForm(QStringLiteral("Team"));
            QApplication::processEvents();
            if (QListWidget *l = rw->findChild<QListWidget *>(QStringLiteral("listReps"))) l->setCurrentRow(1);
            QApplication::processEvents();
            save(rw->grab().toImage(), dir, QStringLiteral("running_team.png"));
            rw->runtime()->showForm(QStringLiteral("Dashboard"));
        }
        // Sheets form: workbook shown directly, custom sheet, macro result, pivot, tree
        if (rw->runtime()->formNames().contains(QStringLiteral("Sheets"))) {
            rw->runtime()->showForm(QStringLiteral("Sheets"));
            QApplication::processEvents();
            save(rw->grab().toImage(), dir, QStringLiteral("macro_before.png"));
            rw->runtime()->runMacro(QStringLiteral("MarkTargets"));
            QApplication::processEvents();
            save(rw->grab().toImage(), dir, QStringLiteral("sheets_and_macros.png"));
            save(rw->grab().toImage(), dir, QStringLiteral("macro_after.png"));
            rw->runtime()->showForm(QStringLiteral("Dashboard"));
        }
        // AI Assistant widget placed on a form: suggested actions, then a report and the red flags
        if (rw->runtime()->formNames().contains(QStringLiteral("AiInsights"))) {
            rw->runtime()->showForm(QStringLiteral("AiInsights"));
            QApplication::processEvents();
            if (AiPanel *p = rw->findChild<AiPanel *>()) {
                p->setAlertPopups(false);
                if (g_skipAiModel) {
                    AiSetup s = p->assistant()->setup();
                    s.support = AiSetup::NoModel;   // the findings only, without the model's summary
                    s.message = QStringLiteral("Screenshot without the AI model: the findings only, no summary.");
                    p->assistant()->setSetup(s);
                }
                QApplication::processEvents();
                save(rw->grab().toImage(), dir, QStringLiteral("ai_widget.png"));
                QList<AiAction> acts = p->assistant()->actions();
                foreach (const AiAction &a, acts) if (a.kind == QLatin1String("report")) { p->runActionNow(a); break; }
                QApplication::processEvents();
                save(rw->grab().toImage(), dir, QStringLiteral("ai_widget_report.png"));
                p->clearChat();
                foreach (const AiAction &a, acts) if (a.kind == QLatin1String("redflags")) { p->runActionNow(a); break; }
                QApplication::processEvents();
                save(rw->grab().toImage(), dir, QStringLiteral("ai_widget_redflags.png"));
                p->clearChat();
                foreach (const AiAction &a, acts) if (a.kind == QLatin1String("top")) { p->runActionNow(a); break; }
                p->askNow(QStringLiteral("what's the latest news?"));
                QApplication::processEvents();
                save(rw->grab().toImage(), dir, QStringLiteral("ai_widget_top.png"));
            }
            rw->runtime()->showForm(QStringLiteral("Dashboard"));
        }
        ReportBuilder r(w.database());
        r.setTitle(QStringLiteral("Data analysis report"));
        r.fullAnalysis(QStringList() << QStringLiteral("Sales"), true);
        ReportWindow *rep = new ReportWindow(r, &w);
        rep->resize(1000, 900);
        rep->show();
        QApplication::processEvents();
        save(rep->grab().toImage(), dir, QStringLiteral("report.png"));
        rep->close();
        rw->close();
    }

    // Converting a module to another language: the VBA macro module becomes Python
    if (w.canvas(QStringLiteral("Sheets"))) {
        w.showFormTab(QStringLiteral("Sheets"));
        w.setDesignSplit(420, 520);
        w.codePanel()->selectModule(QStringLiteral("SheetMacros"));
        QApplication::processEvents();
        if (w.codePanel()->convertModule(QStringLiteral("python"))) {
            QApplication::processEvents();
            save(w.grab().toImage(), dir, QStringLiteral("converted_code.png"));
            // run the converted macro: the custom sheet is rebuilt first so Status starts as "-"
            SheetBuilder::rebuildAll(*w.database());
            RuntimeWindow *rw2 = w.runApp();
            if (rw2) {
                rw2->resize(1240, 860);
                rw2->runtime()->showForm(QStringLiteral("Sheets"));
                rw2->runtime()->runMacro(QStringLiteral("MarkTargets"));
                rw2->runtime()->scripts()->waitForPython(20000);
                QApplication::processEvents();
                save(rw2->grab().toImage(), dir, QStringLiteral("converted_macro_run.png"));
                rw2->close();
            }
        }
        w.discardChanges();   // the conversion was only for the screenshots
    }

#ifndef SGAB_NO_LLM   // the no-LLM edition has no "Design with AI"
    // AI app designer: a form described in plain words (with typos), refined by chat, tried and applied
    {
        AiDesignerDialog *d = w.aiDesigner();
        d->resize(1560, 920);
        d->setCodeLanguage(QStringLiteral("javascript"));
        d->show();
        d->startFor(QString());
        QApplication::processEvents();
        save(d->grab().toImage(), dir, QStringLiteral("ai_designer_start.png"));
        d->send(QStringLiteral("form to add new custmers with name, city, segment and credit limt, name is requird, and a list of them with serch"));
        d->send(QStringLiteral("add a delete buton"));
        d->tabs()->setCurrentIndex(0);
        QApplication::processEvents();
        save(d->grab().toImage(), dir, QStringLiteral("ai_designer.png"));
        d->tabs()->setCurrentIndex(1);
        QApplication::processEvents();
        save(d->grab().toImage(), dir, QStringLiteral("ai_designer_explain.png"));
        d->tabs()->setCurrentIndex(2);
        QApplication::processEvents();
        save(d->grab().toImage(), dir, QStringLiteral("ai_designer_code.png"));
        // try it on a copy of the data: type a customer and press Save
        if (RuntimeWindow *rw = d->tryIt()) {
            rw->resize(1100, 760);
            QApplication::processEvents();
            if (QLineEdit *e = rw->findChild<QLineEdit *>(QStringLiteral("txtCustomer"))) e->setText(QStringLiteral("Contoso Ltd"));
            if (QComboBox *c = rw->findChild<QComboBox *>(QStringLiteral("cboCity"))) c->setEditText(QStringLiteral("Lisbon"));
            if (QLineEdit *e = rw->findChild<QLineEdit *>(QStringLiteral("txtCity"))) e->setText(QStringLiteral("Lisbon"));
            if (QSpinBox *sp = rw->findChild<QSpinBox *>(QStringLiteral("spnCreditLimit"))) sp->setValue(25000);
            rw->runtime()->setHeadless(true);
            if (QAbstractButton *b = rw->findChild<QAbstractButton *>(QStringLiteral("btnSave"))) b->click();
            QApplication::processEvents();
            if (QLineEdit *e = rw->findChild<QLineEdit *>(QStringLiteral("searchSearch"))) e->setText(QStringLiteral("Contoso"));
            QApplication::processEvents();
            save(rw->grab().toImage(), dir, QStringLiteral("ai_try_it.png"));
            rw->close();
        }
        // a dashboard, then a change by chat
        d->startFor(QString());
        d->send(QStringLiteral("sales dashbord with totl amount and a chart by regoin"));
        d->send(QStringLiteral("make the chart a pie"));
        d->tabs()->setCurrentIndex(0);
        QApplication::processEvents();
        save(d->grab().toImage(), dir, QStringLiteral("ai_dashboard.png"));
        if (d->apply()) {
            d->hide();
            w.setDesignSplit(560, 300);
            QApplication::processEvents();
            save(w.grab().toImage(), dir, QStringLiteral("ai_applied.png"));
            w.undoAiDesign();
        }
        d->close();
        w.discardChanges();
    }

#endif

    // Offline AI data assistant: real answers when the AI pack is next to the builder
    if (AiPanel *ai = w.aiPanel()) {
        w.mainTabs()->setCurrentWidget(ai);
        ai->setAlertPopups(false);
        ai->clearChat();
        QApplication::processEvents();
        if (!g_skipAiModel && ai->assistant()->runSetup().usable()) {
            QElapsedTimer t;
            t.start();
            ai->askNow(QStringLiteral("totl amout by regoin"));
            ai->askNow(QStringLiteral("whcih prodcut sold the most units in the est?"));
            QApplication::processEvents();
            save(w.grab().toImage(), dir, QStringLiteral("ai_assistant.png"));
            ai->clearChat();
            ai->askNow(QStringLiteral("analyse the sales tabel and give recomendations"));
            QApplication::processEvents();
            save(w.grab().toImage(), dir, QStringLiteral("ai_analysis.png"));
            ai->clearChat();
            ai->askNow(QStringLiteral("write me a poem about the sea"));
            ai->askNow(QStringLiteral("what is the profit margin of each product?"));
            ai->askNow(QStringLiteral("total amount in region mars"));
            QApplication::processEvents();
            save(w.grab().toImage(), dir, QStringLiteral("ai_alerts.png"));
            QTextStream(stdout) << "AI screenshots took " << t.elapsed() / 1000 << " s\n";
            AiEngine::shared()->stop();
        } else {
            save(w.grab().toImage(), dir, QStringLiteral("ai_assistant.png"));
        }
        w.mainTabs()->setCurrentIndex(0);
    }
    loginScreenshots(w, dir, projectPath);
    return 0;
}

int main(int argc, char *argv[])
{
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("SuperGUIAppBuilder"));
    QApplication::setApplicationName(QStringLiteral("Super GUI App Builder"));
    QApplication::setApplicationVersion(QStringLiteral(SGAB_VERSION));
    {
        // --theme light|dark|system for this run; otherwise the last choice (View > Theme)
        QStringList a = app.arguments();
        int ti = a.indexOf(QStringLiteral("--theme"));
        Theme::apply(ti > 0 && ti + 1 < a.size() ? Theme::modeFromName(a.at(ti + 1)) : Theme::savedMode());
    }

    QStringList args = app.arguments();
    args.removeFirst();
    if (args.contains(QStringLiteral("--help")) || args.contains(QStringLiteral("-h"))) { usage(); return 0; }

    int i = args.indexOf(QStringLiteral("--run"));
    if (i >= 0) {
        Project p;
        QString err;
        if (i + 1 >= args.size() || !Project::load(args.at(i + 1), p, &err)) { QTextStream(stderr) << "Cannot load project: " << err << "\n"; return 2; }
        AppRuntime *rt = new AppRuntime(p);
        if (!rt->start(&err)) { QTextStream(stderr) << err << "\n"; return 3; }
        RuntimeWindow *w = new RuntimeWindow(rt);
        w->show();
        return app.exec();
    }
    i = args.indexOf(QStringLiteral("--import-excel"));
    if (i >= 0) {
        if (i + 2 >= args.size()) { usage(); return 1; }
        Database db;
        if (!db.open(args.at(i + 2))) { QTextStream(stderr) << db.lastError() << "\n"; return 2; }
        QString err;
        QList<ImportResult> res = Importer::importFile(db, args.at(i + 1), QStringList(), QString(), !args.contains(QStringLiteral("--append")), &err);
        if (!err.isEmpty()) { QTextStream(stderr) << err << "\n"; return 3; }
        int rc = 0;
        foreach (const ImportResult &r, res) {
            if (r.ok()) QTextStream(stdout) << r.sheet << " -> " << r.table << ": " << r.rows << " rows, columns " << r.columns.join(QStringLiteral(", ")) << "\n";
            else { QTextStream(stderr) << r.sheet << ": " << r.error << "\n"; rc = 4; }
        }
        return rc;
    }
    i = args.indexOf(QStringLiteral("--build-sheet"));
    if (i >= 0) {
        // --build-sheet data.db definition.json : create a custom sheet (see Data > Design custom sheet)
        if (i + 2 >= args.size()) { usage(); return 1; }
        Database db;
        if (!db.open(args.at(i + 1))) { QTextStream(stderr) << db.lastError() << "\n"; return 2; }
        QFile f(args.at(i + 2));
        if (!f.open(QIODevice::ReadOnly)) { QTextStream(stderr) << "Cannot read " << args.at(i + 2) << "\n"; return 2; }
        QString err;
        int n = SheetBuilder::build(db, SheetDefinition::fromJson(QJsonDocument::fromJson(f.readAll()).object()), &err);
        if (n < 0) { QTextStream(stderr) << err << "\n"; return 3; }
        QTextStream(stdout) << "Built custom sheet with " << n << " rows\n";
        return 0;
    }
    i = args.indexOf(QStringLiteral("--ai-ask"));
    if (i >= 0) {
        if (i + 1 >= args.size()) { usage(); return 1; }
        QString dbPath = args.at(i + 1);
        if (dbPath.endsWith(QLatin1String(".sgab"), Qt::CaseInsensitive)) {
            Project p;
            QString err;
            if (!Project::load(dbPath, p, &err)) { QTextStream(stderr) << err << "\n"; return 2; }
            dbPath = p.databasePath();
        }
        Database db;
        if (!db.open(dbPath)) { QTextStream(stderr) << db.lastError() << "\n"; return 2; }
        return aiCommandLine(db, args.mid(i + 2));
    }
    i = args.indexOf(QStringLiteral("--add-user"));
    if (i >= 0) {
        // --add-user app.sgab|data.db user password [role] [full name]: an account for sign-in (Data > Users and sign-in)
        if (i + 3 >= args.size()) { usage(); return 1; }
        QString dbPath = args.at(i + 1);
        int minLen = 8;
        if (dbPath.endsWith(QLatin1String(".sgab"), Qt::CaseInsensitive)) {
            Project p;
            QString err;
            if (!Project::load(dbPath, p, &err)) { QTextStream(stderr) << err << "\n"; return 2; }
            dbPath = p.databasePath();
            minLen = p.minPasswordLength;
        }
        Database db;
        if (!db.open(dbPath)) { QTextStream(stderr) << db.lastError() << "\n"; return 2; }
        Auth::UserStore store(&db);
        QString err;
        if (!store.addUser(args.at(i + 2), args.at(i + 3), i + 4 < args.size() ? args.at(i + 4) : QStringLiteral("user"),
                           i + 5 < args.size() ? args.at(i + 5) : QString(), minLen, &err)) {
            QTextStream(stderr) << err << "\n";
            return 3;
        }
        QTextStream(stdout) << "Added user " << args.at(i + 2).trimmed() << " (" << store.user(args.at(i + 2)).role << ")\n";
        return 0;
    }
    i = args.indexOf(QStringLiteral("--ai-dataset"));
    if (i >= 0) {
        // --ai-dataset data.db|project.sgab requests.jsonl: prompts in the specialized models' format (tools/train_models)
        if (i + 2 >= args.size()) { usage(); return 1; }
        Project p;
        QString dbPath = args.at(i + 1);
        if (dbPath.endsWith(QLatin1String(".sgab"), Qt::CaseInsensitive)) {
            QString err;
            if (!Project::load(dbPath, p, &err)) { QTextStream(stderr) << err << "\n"; return 2; }
            dbPath = p.databasePath();
        }
        Database db;
        if (!db.open(dbPath)) { QTextStream(stderr) << db.lastError() << "\n"; return 2; }
        return aiDatasetCommandLine(db, p, args.at(i + 2));
    }
    i = args.indexOf(QStringLiteral("--ai-design"));
    if (i >= 0) {
        if (i + 1 >= args.size()) { usage(); return 1; }
        Project p;
        QString err;
        if (!Project::load(args.at(i + 1), p, &err)) { QTextStream(stderr) << err << "\n"; return 2; }
        Database db;
        if (!db.open(p.databasePath())) { QTextStream(stderr) << db.lastError() << "\n"; return 2; }
        QStringList reqs = args.mid(i + 2);
        const bool requireModel = reqs.removeAll(QStringLiteral("--require-model")) > 0;
        return aiDesignCommandLine(db, p, reqs, requireModel);
    }
    i = args.indexOf(QStringLiteral("--export-exe"));
    if (i >= 0) {
        if (i + 2 >= args.size()) { usage(); return 1; }
        Project p;
        QString err;
        if (!Project::load(args.at(i + 1), p, &err)) { QTextStream(stderr) << err << "\n"; return 2; }
        QStringList log;
        // One single program file by default; --folder gives the program plus its runtime files.
        const bool single = !args.contains(QStringLiteral("--folder")) && !ExportExeDialog::launcherPath().isEmpty();
        bool ok = ExportExeDialog::exportApp(p, p.databasePath(), args.at(i + 2), true, true, true, &log, &err, single,
                                             args.contains(QStringLiteral("--with-ai")));
        foreach (const QString &l, log) QTextStream(stdout) << l << "\n";
        if (!ok) { QTextStream(stderr) << err << "\n"; return 3; }
        return 0;
    }

    i = args.indexOf(QStringLiteral("--screenshots"));
    if (i >= 0 && QApplication::font().family() != QLatin1String("Inter") && QFontDatabase().families().contains(QStringLiteral("DejaVu Sans"))
        && !QFontDatabase().families().contains(QStringLiteral("Segoe UI"))) {
        // same font everywhere in documentation shots taken on Linux (set before any window exists)
        QFont f(QStringLiteral("DejaVu Sans"));
        f.setPointSize(9);
        QApplication::setFont(f);
    }
    MainWindow w;
    if (i >= 0) {
        QString dir = i + 1 < args.size() ? args.at(i + 1) : QStringLiteral("screenshots");
        QString project = i + 2 < args.size() ? args.at(i + 2) : QString();
        g_skipAiModel = args.contains(QStringLiteral("--no-ai-model"));
        int rc = screenshots(w, dir, project);
        w.close();
        return rc;
    }
    w.show();
    foreach (const QString &a, args)
        if (!a.startsWith('-') && QFileInfo(a).suffix().compare(QLatin1String("sgab"), Qt::CaseInsensitive) == 0) { w.openProject(a); break; }
    return app.exec();
}
