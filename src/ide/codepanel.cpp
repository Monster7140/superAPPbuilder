#include "codepanel.h"
#include "codeconverter.h"
#include "codeeditor.h"
#include "snippets.h"
#include "transpiler.h"
#include "widgetregistry.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSplitter>
#include <QMenu>
#include <QMessageBox>
#include <QRegExp>
#include <QStyle>
#include <QTextBlock>
#include <QToolButton>
#include <QVBoxLayout>

static QToolButton *toolButton(const QString &text, const QString &tip, QWidget *parent, const QIcon &icon = QIcon())
{
    QToolButton *b = new QToolButton(parent);
    b->setText(text);
    b->setToolTip(tip);
    b->setAutoRaise(true);
    if (!icon.isNull()) { b->setIcon(icon); b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon); }
    return b;
}

CodePanel::CodePanel(QWidget *parent) : QWidget(parent)
{
    QVBoxLayout *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(2);

    QHBoxLayout *bar = new QHBoxLayout;
    bar->setContentsMargins(4, 2, 4, 0);
    QLabel *ml = new QLabel(tr("<b>Module</b>"), this);
    m_modules = new QComboBox(this);
    m_modules->setMinimumWidth(140);
    m_modules->setToolTip(tr("Script modules. Every module can use a different language; all modules share the same widgets, database and globals."));
    QToolButton *add = toolButton(tr("+"), tr("Add a module"), this);
    QToolButton *ren = toolButton(tr("Rename"), tr("Rename the module"), this);
    QToolButton *del = toolButton(tr("Delete"), tr("Delete the module"), this);
    m_language = new QComboBox(this);
    foreach (const QString &l, Project::languages()) m_language->addItem(Project::languageLabel(l), l);
    m_language->setToolTip(tr("Language of this module"));

    m_convert = toolButton(tr("Convert to"), tr("Convert this module's code to another language (you see the result before it is applied)"), this,
                           style()->standardIcon(QStyle::SP_BrowserReload));
    m_convert->setObjectName(QStringLiteral("convertButton"));
    m_convert->setPopupMode(QToolButton::InstantPopup);
    m_convert->setMenu(new QMenu(m_convert));
    connect(m_convert->menu(), SIGNAL(aboutToShow()), this, SLOT(buildConvertMenu()));

    m_snippets = toolButton(tr("Code blocks"), tr("Insert ready-made code blocks for Excel, database, widgets, charts and reports"), this,
                            style()->standardIcon(QStyle::SP_FileDialogContentsView));
    m_snippets->setPopupMode(QToolButton::InstantPopup);
    m_snippets->setMenu(new QMenu(m_snippets));
    connect(m_snippets->menu(), SIGNAL(aboutToShow()), this, SLOT(buildSnippetMenu()));

    m_handlers = toolButton(tr("Event handler"), tr("Create or jump to the handler of a widget event"), this,
                            style()->standardIcon(QStyle::SP_ArrowRight));
    m_handlers->setPopupMode(QToolButton::InstantPopup);
    m_handlers->setMenu(new QMenu(m_handlers));
    connect(m_handlers->menu(), SIGNAL(aboutToShow()), this, SLOT(buildHandlerMenu()));

    QToolButton *check = toolButton(tr("Check"), tr("Translate and load all modules and report errors (Ctrl+Shift+B)"), this,
                                    style()->standardIcon(QStyle::SP_DialogApplyButton));
    m_translate = toolButton(tr("Show JavaScript"), tr("Show the JavaScript this module is translated to"), this);
    QToolButton *run = toolButton(tr("Run"), tr("Run the app (F5)"), this, style()->standardIcon(QStyle::SP_MediaPlay));

    bar->addWidget(ml);
    bar->addWidget(m_modules);
    bar->addWidget(add);
    bar->addWidget(ren);
    bar->addWidget(del);
    bar->addSpacing(12);
    bar->addWidget(new QLabel(tr("Language"), this));
    bar->addWidget(m_language);
    bar->addWidget(m_convert);
    bar->addSpacing(12);
    bar->addWidget(m_snippets);
    bar->addWidget(m_handlers);
    bar->addStretch(1);
    bar->addWidget(m_translate);
    bar->addWidget(check);
    bar->addWidget(run);
    v->addLayout(bar);

    m_editor = new CodeEditor(this);
    v->addWidget(m_editor, 1);
    m_hint = new QLabel(this);
    m_hint->setStyleSheet(QStringLiteral("color: #666; padding: 1px 6px;"));
    m_hint->setWordWrap(true);
    v->addWidget(m_hint);

    connect(m_modules, SIGNAL(currentIndexChanged(int)), this, SLOT(moduleChosen(int)));
    connect(m_language, SIGNAL(currentIndexChanged(int)), this, SLOT(languageChosen(int)));
    connect(add, SIGNAL(clicked()), this, SLOT(addModule()));
    connect(ren, SIGNAL(clicked()), this, SLOT(renameModule()));
    connect(del, SIGNAL(clicked()), this, SLOT(removeModule()));
    connect(m_translate, SIGNAL(clicked()), this, SLOT(showTranslation()));
    connect(check, SIGNAL(clicked()), this, SIGNAL(checkRequested()));
    connect(run, SIGNAL(clicked()), this, SIGNAL(runRequested()));
    connect(m_editor, &QPlainTextEdit::textChanged, this, [this]() {
        if (m_loading) return;
        m_editor->setErrorLine(0);
        emit modified();
    });
}

void CodePanel::setProject(Project *project)
{
    m_project = project;
    m_loading = true;
    m_modules->clear();
    m_current = -1;
    if (m_project) {
        if (m_project->scripts.isEmpty()) m_project->scripts << ScriptModule();
        foreach (const ScriptModule &m, m_project->scripts) m_modules->addItem(m.name);
    }
    m_loading = false;
    if (m_modules->count()) {
        m_modules->setCurrentIndex(0);
        moduleChosen(0);
    }
}

ScriptModule *CodePanel::module()
{
    if (!m_project || m_current < 0 || m_current >= m_project->scripts.size()) return 0;
    return &m_project->scripts[m_current];
}

void CodePanel::commit()
{
    if (ScriptModule *m = module()) m->code = m_editor->toPlainText();
}

QString CodePanel::currentModule() const
{
    return m_modules->currentText();
}

void CodePanel::selectModule(const QString &name)
{
    int i = m_modules->findText(name, Qt::MatchFixedString);
    if (i >= 0) m_modules->setCurrentIndex(i);
}

void CodePanel::moduleChosen(int index)
{
    if (m_loading) return;
    commit();
    m_current = index;
    loadEditor();
}

void CodePanel::loadEditor()
{
    ScriptModule *m = module();
    m_loading = true;
    m_editor->setPlainText(m ? m->code : QString());
    QString lang = m ? m->language : QStringLiteral("javascript");
    m_language->setCurrentIndex(qMax(0, m_language->findData(lang)));
    m_editor->setLanguage(lang);
    m_editor->setEnabled(m != 0);
    m_translate->setEnabled(lang != QLatin1String("javascript") && lang != QLatin1String("python"));
    static const char *hints[][2] = {
        { "javascript", "JavaScript runs natively. Handlers: function btnSave_clicked() { ... }. Objects: app, db, excel, analysis, report and every widget by name." },
        { "python", "Python 3 runs in a local Python process (offline). Handlers: def btnSave_clicked(): ...  Same objects: app, db, excel, analysis, report, widgets." },
        { "vba", "VBA is translated to JavaScript. Handlers: Sub btnSave_Click() ... End Sub. MsgBox, Debug.Print, For Each, With, Select Case, Format..." },
        { "csharp", "C# subset translated to JavaScript. Handlers: void btnSave_Click() { }. Console.WriteLine, MessageBox.Show, List, Dictionary, foreach, LINQ-free." },
        { "java", "Java subset translated to JavaScript. Handlers: void btnSave_clicked() { }. System.out.println, ArrayList, HashMap, enhanced for." },
        { "cpp", "C++ subset translated to JavaScript. Handlers: void btnSave_clicked() { }. std::cout, std::vector, std::map, range-for, auto." },
    };
    for (unsigned i = 0; i < sizeof(hints) / sizeof(hints[0]); ++i)
        if (lang == QLatin1String(hints[i][0])) m_hint->setText(tr(hints[i][1]));
    m_loading = false;
}

void CodePanel::languageChosen(int index)
{
    if (m_loading) return;
    ScriptModule *m = module();
    if (!m) return;
    QString lang = m_language->itemData(index).toString();
    if (lang == m->language) return;
    commit();
    if (!m->code.trimmed().isEmpty()) {
        QMessageBox box(QMessageBox::Question, tr("Change language"),
                        tr("Module \"%1\" is written in %2. Convert its code to %3?")
                            .arg(m->name, Project::languageLabel(m->language), Project::languageLabel(lang)),
                        QMessageBox::NoButton, this);
        box.setInformativeText(tr("You see the converted code next to the original before anything changes. "
                                  "Anything that has no equivalent in %1 is kept as a TODO comment with the original line.")
                                   .arg(Project::languageLabel(lang)));
        QPushButton *convert = box.addButton(tr("Convert the code"), QMessageBox::AcceptRole);
        QPushButton *newModule = box.addButton(tr("New empty %1 module").arg(Project::languageLabel(lang)), QMessageBox::ActionRole);
        QPushButton *keep = box.addButton(tr("Keep the text as it is"), QMessageBox::ActionRole);
        box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(convert);
        box.exec();
        QAbstractButton *b = box.clickedButton();
        if (b == convert) {
            convertModule(lang);
            loadEditor();
            return;
        }
        if (b != newModule && b != keep) { loadEditor(); return; }
        if (b == newModule) {
            ScriptModule nm;
            nm.language = lang;
            QString base = Project::languageLabel(lang).remove(QRegExp(QStringLiteral("[^A-Za-z0-9]")));
            nm.name = base;
            int n = 2;
            while (m_modules->findText(nm.name, Qt::MatchFixedString) >= 0) nm.name = base + QString::number(n++);
            nm.code = Snippets::handlerStub(lang, QStringLiteral("app"), QStringLiteral("start")).mid(1);
            m_project->scripts << nm;
            m_modules->addItem(nm.name);
            m_modules->setCurrentIndex(m_modules->count() - 1);
            emit modified();
            return;
        }
    }
    m->language = lang;
    loadEditor();
    emit modified();
}

void CodePanel::buildConvertMenu()
{
    QMenu *menu = m_convert->menu();
    menu->clear();
    ScriptModule *m = module();
    foreach (const QString &l, Project::languages()) {
        if (m && l == m->language) continue;
        QAction *a = menu->addAction(Project::languageLabel(l));
        a->setData(l);
        connect(a, &QAction::triggered, this, [this, l]() { commit(); convertModule(l); loadEditor(); });
    }
}

bool CodePanel::convertModule(const QString &language)
{
    ScriptModule *m = module();
    if (!m || language == m->language) return false;
    commit();
    CodeConverter::Result r = CodeConverter::convert(m->code, m->language, language, m_project ? m_project->widgetNames() : QStringList(), m->name);
    if (!r.ok) {
        QMessageBox::warning(this, tr("Convert code"),
                             tr("The %1 code could not be converted, so nothing was changed.\n\n%2")
                                 .arg(Project::languageLabel(m->language), r.error));
        return false;
    }
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("convertDialog"));
    dlg.setWindowTitle(tr("Convert module %1: %2 to %3").arg(m->name, Project::languageLabel(m->language), Project::languageLabel(language)));
    dlg.resize(1100, 680);
    QVBoxLayout *l = new QVBoxLayout(&dlg);
    QLabel *intro = new QLabel(r.warnings.isEmpty()
        ? tr("Everything was converted. Check the result, then apply it. Handlers keep their names, so the widgets stay connected.")
        : tr("%n part(s) could not be converted. They are kept as TODO comments with the original code, listed below.", "", r.warnings.size()),
        &dlg);
    intro->setWordWrap(true);
    l->addWidget(intro);
    QSplitter *split = new QSplitter(Qt::Horizontal, &dlg);
    QWidget *left = new QWidget(split), *right = new QWidget(split);
    QVBoxLayout *ll = new QVBoxLayout(left), *rl = new QVBoxLayout(right);
    ll->setContentsMargins(0, 0, 0, 0);
    rl->setContentsMargins(0, 0, 0, 0);
    ll->addWidget(new QLabel(tr("<b>Now: %1</b>").arg(Project::languageLabel(m->language)), left));
    rl->addWidget(new QLabel(tr("<b>After: %1</b>").arg(Project::languageLabel(language)), right));
    CodeEditor *before = new CodeEditor(left);
    before->setObjectName(QStringLiteral("originalCode"));
    before->setLanguage(m->language);
    before->setPlainText(m->code);
    before->setReadOnly(true);
    CodeEditor *after = new CodeEditor(right);
    after->setObjectName(QStringLiteral("convertedCode"));
    after->setLanguage(language);
    after->setPlainText(r.code);
    ll->addWidget(before);
    rl->addWidget(after);
    split->addWidget(left);
    split->addWidget(right);
    l->addWidget(split, 1);
    if (!r.warnings.isEmpty()) {
        QListWidget *w = new QListWidget(&dlg);
        w->setObjectName(QStringLiteral("conversionWarnings"));
        w->addItems(r.warnings);
        w->setMaximumHeight(110);
        l->addWidget(w);
    }
    QLabel *note = new QLabel(tr("You can still edit the converted code on the right before applying it."), &dlg);
    note->setStyleSheet(QStringLiteral("color: #666;"));
    l->addWidget(note);
    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Cancel, &dlg);
    QPushButton *apply = bb->addButton(tr("Apply: switch to %1").arg(Project::languageLabel(language)), QDialogButtonBox::AcceptRole);
    apply->setObjectName(QStringLiteral("applyConversion"));
    apply->setDefault(true);
    connect(bb, SIGNAL(accepted()), &dlg, SLOT(accept()));
    connect(bb, SIGNAL(rejected()), &dlg, SLOT(reject()));
    l->addWidget(bb);
    if (dlg.exec() != QDialog::Accepted) return false;
    m = module();
    if (!m) return false;
    m->language = language;
    m->code = after->toPlainText();
    loadEditor();
    emit modified();
    return true;
}

void CodePanel::addModule()
{
    if (!m_project) return;
    bool ok = false;
    QString lang = QInputDialog::getItem(this, tr("New module"), tr("Language:"),
        [](){ QStringList l; foreach (const QString &id, Project::languages()) l << Project::languageLabel(id); return l; }(), 0, false, &ok);
    if (!ok) return;
    QString id;
    foreach (const QString &l, Project::languages()) if (Project::languageLabel(l) == lang) id = l;
    QString name = QInputDialog::getText(this, tr("New module"), tr("Module name:"), QLineEdit::Normal,
                                         QStringLiteral("Module%1").arg(m_project->scripts.size() + 1), &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    if (m_modules->findText(name, Qt::MatchFixedString) >= 0) { QMessageBox::warning(this, tr("New module"), tr("A module with that name exists.")); return; }
    commit();
    ScriptModule m;
    m.name = name;
    m.language = id;
    m.code = Snippets::handlerStub(id, QStringLiteral("app"), QStringLiteral("start")).mid(1);
    m_project->scripts << m;
    m_modules->addItem(name);
    m_modules->setCurrentIndex(m_modules->count() - 1);
    emit modified();
}

void CodePanel::renameModule()
{
    ScriptModule *m = module();
    if (!m) return;
    bool ok = false;
    QString name = QInputDialog::getText(this, tr("Rename module"), tr("Module name:"), QLineEdit::Normal, m->name, &ok).trimmed();
    if (!ok || name.isEmpty() || name == m->name) return;
    if (m_modules->findText(name, Qt::MatchFixedString) >= 0) { QMessageBox::warning(this, tr("Rename module"), tr("A module with that name exists.")); return; }
    m->name = name;
    m_modules->setItemText(m_current, name);
    emit modified();
}

void CodePanel::removeModule()
{
    ScriptModule *m = module();
    if (!m) return;
    if (QMessageBox::question(this, tr("Delete module"), tr("Delete module \"%1\" and its code?").arg(m->name)) != QMessageBox::Yes) return;
    int idx = m_current;
    m_project->scripts.removeAt(idx);
    if (m_project->scripts.isEmpty()) m_project->scripts << ScriptModule();
    m_current = -1;
    setProject(m_project);
    m_modules->setCurrentIndex(qMin(idx, m_modules->count() - 1));
    emit modified();
}

void CodePanel::showTranslation()
{
    ScriptModule *m = module();
    if (!m) return;
    commit();
    Transpiler::Result r = Transpiler::toJavaScript(m->code, m->language, m_project ? m_project->widgetNames() : QStringList());
    QDialog d(this);
    d.setWindowTitle(tr("%1 translated to JavaScript").arg(m->name));
    d.resize(820, 620);
    QVBoxLayout *l = new QVBoxLayout(&d);
    CodeEditor *view = new CodeEditor(&d);
    view->setReadOnly(true);
    view->setPlainText(r.js);
    l->addWidget(view, 1);
    if (!r.errors.isEmpty() || !r.warnings.isEmpty()) {
        QLabel *msg = new QLabel(QStringLiteral("<span style='color:#b00'>%1</span><br>%2")
                                     .arg(r.errors.join(QStringLiteral("<br>")).toHtmlEscaped(), r.warnings.join(QStringLiteral("<br>")).toHtmlEscaped()), &d);
        msg->setWordWrap(true);
        l->addWidget(msg);
    }
    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Close, &d);
    connect(bb, SIGNAL(rejected()), &d, SLOT(reject()));
    l->addWidget(bb);
    d.exec();
}

void CodePanel::buildSnippetMenu()
{
    QMenu *menu = m_snippets->menu();
    menu->clear();
    ScriptModule *m = module();
    if (!m) return;
    QHash<QString, QMenu *> groups;
    foreach (const Snippet &s, Snippets::forLanguage(m->language)) {
        QString group = s.title.section(':', 0, 0).trimmed();
        QString title = s.title.section(':', 1).trimmed();
        if (title.isEmpty()) { title = group; group = tr("General"); }
        QMenu *g = groups.value(group);
        if (!g) { g = menu->addMenu(group); groups.insert(group, g); }
        QAction *a = g->addAction(title);
        QString code = s.code;
        connect(a, &QAction::triggered, this, [this, code]() { m_editor->insertBlock(code); });
    }
}

void CodePanel::buildHandlerMenu()
{
    QMenu *menu = m_handlers->menu();
    menu->clear();
    if (!m_project) return;
    QMenu *app = menu->addMenu(tr("Application"));
    connect(app->addAction(QStringLiteral("app_start")), &QAction::triggered, this, [this]() { insertHandler(QStringLiteral("app"), QStringLiteral("start")); });
    foreach (const FormModel &f, m_project->forms) {
        QMenu *fm = menu->addMenu(f.name);
        QString fname = f.name;
        connect(fm->addAction(fname + QStringLiteral("_load")), &QAction::triggered, this, [this, fname]() { insertHandler(fname, QStringLiteral("load")); });
        foreach (const WidgetItem &w, f.widgets) {
            const WidgetType *t = WidgetRegistry::instance().type(w.type);
            if (!t || t->events.isEmpty()) continue;
            QMenu *wm = fm->addMenu(WidgetRegistry::icon(*t), w.name);
            foreach (const QString &ev, t->events) {
                QString wname = w.name;
                connect(wm->addAction(wname + '_' + ev), &QAction::triggered, this, [this, wname, ev]() { insertHandler(wname, ev); });
            }
        }
    }
}

bool CodePanel::findHandler(const QString &key, QString *moduleName, int *line) const
{
    if (!m_project) return false;
    QRegExp decl(QStringLiteral("^\\s*(?:(?:public|private|static|protected|async|function|def|sub|void|auto|function)\\s+)+([A-Za-z_][A-Za-z0-9_]*)\\s*\\("),
                 Qt::CaseInsensitive);
    QRegExp jsVar(QStringLiteral("^\\s*(?:var|let|const)?\\s*([A-Za-z_][A-Za-z0-9_]*)\\s*=\\s*function"));
    foreach (const ScriptModule &m, m_project->scripts) {
        QStringList lines = m.code.split('\n');
        for (int i = 0; i < lines.size(); ++i) {
            QString name;
            if (decl.indexIn(lines.at(i)) >= 0) name = decl.cap(1);
            else if (jsVar.indexIn(lines.at(i)) >= 0) name = jsVar.cap(1);
            if (!name.isEmpty() && Transpiler::handlerKey(name) == key) {
                *moduleName = m.name;
                *line = i + 1;
                return true;
            }
        }
    }
    return false;
}

void CodePanel::insertHandler(const QString &widget, const QString &event)
{
    if (!m_project) return;
    commit();
    QString moduleName;
    int line = 0;
    if (findHandler(Transpiler::handlerKey(widget + '_' + event), &moduleName, &line)) {
        selectModule(moduleName);
        m_editor->goToLine(line + 1);
        return;
    }
    ScriptModule *m = module();
    if (!m) return;
    QString stub = Snippets::handlerStub(m->language, widget, event);
    QTextCursor c = m_editor->textCursor();
    c.movePosition(QTextCursor::End);
    m_editor->setTextCursor(c);
    if (!m_editor->toPlainText().isEmpty() && !m_editor->toPlainText().endsWith('\n')) m_editor->insertPlainText(QStringLiteral("\n"));
    m_editor->insertPlainText(stub);
    commit();
    // stub = "\n<declaration>\n<body>\n...": put the cursor at the end of the first body line
    int bodyLine = m_editor->document()->blockCount() - stub.count('\n') + 2;
    m_editor->goToLine(bodyLine);
    if (m_editor->textCursor().block().text().trimmed() == QLatin1String("{")) m_editor->goToLine(bodyLine + 1);
    QTextCursor end = m_editor->textCursor();
    end.movePosition(QTextCursor::EndOfBlock);
    m_editor->setTextCursor(end);
}

void CodePanel::showError(const QString &moduleName, int line)
{
    selectModule(moduleName);
    m_editor->setErrorLine(line);
    if (line > 0) m_editor->goToLine(line);
}

void CodePanel::setCompletionNames(const QStringList &names)
{
    m_editor->setExtraCompletions(names);
}
