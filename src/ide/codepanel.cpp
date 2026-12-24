#include "theme.h"
#include "codepanel.h"
#include "codeconverter.h"
#include "codeeditor.h"
#include "snippets.h"
#include "transpiler.h"
#include "widgetregistry.h"

#include <QComboBox>
#include <QHeaderView>
#include <QLineEdit>
#include <QSettings>
#include <QSplitter>
#include <QTreeWidget>
#include <QKeyEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QPushButton>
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
    bar->addSpacing(12);
    m_snippetToggle = toolButton(tr("Snippets"), tr("Show or hide the snippet explorer: every snippet for this language, searchable. "
                                                     "In the editor, type a snippet prefix (e.g. dbq, fore, msg) and press Tab, or Ctrl+J for the list."), this,
                                 style()->standardIcon(QStyle::SP_FileDialogListView));
    m_snippetToggle->setCheckable(true);
    bar->addWidget(m_snippets);
    bar->addWidget(m_snippetToggle);
    bar->addWidget(m_handlers);
    bar->addStretch(1);
    bar->addWidget(m_translate);
    bar->addWidget(check);
    bar->addWidget(run);
    v->addLayout(bar);

    m_split = new QSplitter(Qt::Horizontal, this);
    m_split->setChildrenCollapsible(false);
    m_editor = new CodeEditor(m_split);
    m_editor->installEventFilter(this);
    m_split->addWidget(m_editor);

    // snippet explorer
    m_snippetPanel = new QWidget(m_split);
    QVBoxLayout *sp = new QVBoxLayout(m_snippetPanel);
    sp->setContentsMargins(4, 0, 0, 0);
    sp->setSpacing(3);
    QLabel *st = new QLabel(tr("<b>SNIPPETS</b>"), m_snippetPanel);
    Theme::setRole(st, QStringLiteral("muted"));
    sp->addWidget(st);
    m_snippetSearch = new QLineEdit(m_snippetPanel);
    m_snippetSearch->setPlaceholderText(tr("Search snippets (name, prefix, API)"));
    m_snippetSearch->setClearButtonEnabled(true);
    sp->addWidget(m_snippetSearch);
    QSplitter *vs = new QSplitter(Qt::Vertical, m_snippetPanel);
    m_snippetTree = new QTreeWidget(vs);
    m_snippetTree->setColumnCount(2);
    m_snippetTree->setHeaderLabels(QStringList() << tr("Snippet") << tr("Prefix"));
    m_snippetTree->setRootIsDecorated(true);
    m_snippetTree->setUniformRowHeights(true);
    m_snippetTree->header()->setStretchLastSection(false);
    m_snippetTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_snippetTree->header()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_snippetTree->header()->resizeSection(1, 78);
    m_snippetTree->setToolTip(tr("Double-click (or Enter) inserts the snippet at the cursor. Tab moves to the next field."));
    QWidget *pv = new QWidget(vs);
    QVBoxLayout *pvl = new QVBoxLayout(pv);
    pvl->setContentsMargins(0, 0, 0, 0);
    pvl->setSpacing(2);
    m_snippetInfo = new QLabel(pv);
    m_snippetInfo->setWordWrap(true);
    m_snippetInfo->setTextFormat(Qt::RichText);
    pvl->addWidget(m_snippetInfo);
    m_snippetPreview = new CodeEditor(pv);
    m_snippetPreview->setReadOnly(true);
    pvl->addWidget(m_snippetPreview, 1);
    QPushButton *ins = new QPushButton(tr("Insert at cursor"), pv);
    ins->setToolTip(tr("Inserts the snippet in the editor; Tab / Shift+Tab move between its fields, Esc leaves them"));
    pvl->addWidget(ins);
    vs->addWidget(m_snippetTree);
    vs->addWidget(pv);
    vs->setStretchFactor(0, 3);
    vs->setStretchFactor(1, 2);
    sp->addWidget(vs, 1);
    m_split->addWidget(m_snippetPanel);
    m_split->setStretchFactor(0, 1);
    m_split->setStretchFactor(1, 0);
    m_split->setSizes(QList<int>() << 900 << 300);
    v->addWidget(m_split, 1);

    QHBoxLayout *status = new QHBoxLayout;
    status->setContentsMargins(0, 0, 0, 0);
    m_hint = new QLabel(this);
    Theme::setRole(m_hint, QStringLiteral("muted")); m_hint->setContentsMargins(6, 1, 6, 1);
    m_hint->setWordWrap(true);
    m_cursorStatus = new QLabel(this);
    Theme::setRole(m_cursorStatus, QStringLiteral("muted"));
    m_cursorStatus->setContentsMargins(6, 1, 8, 1);
    m_cursorStatus->setToolTip(tr("Ctrl+Space suggestions, Ctrl+J snippets, Ctrl+/ comment, Alt+Up/Down move line, Ctrl+F find, Ctrl+H replace, Ctrl+Shift+[ fold"));
    status->addWidget(m_hint, 1);
    status->addWidget(m_cursorStatus, 0, Qt::AlignRight | Qt::AlignTop);
    v->addLayout(status);

    connect(m_snippetSearch, &QLineEdit::textChanged, this, &CodePanel::filterSnippets);
    connect(m_snippetTree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *cur) { snippetChosen(cur); });
    connect(m_snippetTree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *it) { if (it && it->parent()) insertChosenSnippet(); });
    connect(ins, &QPushButton::clicked, this, &CodePanel::insertChosenSnippet);
    connect(m_snippetToggle, &QToolButton::toggled, this, [this](bool on) {
        m_snippetPanel->setVisible(on);
        QSettings().setValue(QStringLiteral("code/snippetPanel"), on);
    });
    connect(m_editor, &QPlainTextEdit::cursorPositionChanged, this, &CodePanel::updateCursorStatus);
    m_snippetToggle->setChecked(QSettings().value(QStringLiteral("code/snippetPanel"), true).toBool());
    m_snippetPanel->setVisible(m_snippetToggle->isChecked());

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
        { "r", "R code runs inside the app, no R installation is needed. Handlers: btnSave_clicked <- function() { ... }. Members with $: db$query(sql), lblTotal$text <- \"...\". Data frames, sapply, aggregate, paste, sprintf..." },
    };
    for (unsigned i = 0; i < sizeof(hints) / sizeof(hints[0]); ++i)
        if (lang == QLatin1String(hints[i][0])) m_hint->setText(tr(hints[i][1]));
    Theme::setRole(m_hint, QStringLiteral("muted"));
    m_notice.clear();
    m_loading = false;
    rebuildSnippetTree();
    updateCursorStatus();
}

void CodePanel::languageChosen(int index)
{
    if (m_loading) return;
    ScriptModule *m = module();
    if (!m) return;
    QString lang = m_language->itemData(index).toString();
    if (lang == m->language) return;
    commit();
    if (m->code.trimmed().isEmpty()) {
        m->language = lang;
        loadEditor();
        emit modified();
        return;
    }
    convertModule(lang);
}

bool CodePanel::convertModule(const QString &language)
{
    ScriptModule *m = module();
    if (!m || language == m->language) return false;
    commit();
    const QString oldLang = m->language;
    CodeConverter::Result r = CodeConverter::convert(m->code, oldLang, language, m_project ? m_project->widgetNames() : QStringList(), m->name);
    if (!r.ok) {
        // keep the original code and language; a short note instead of a dialog
        loadEditor();
        setNotice(tr("Not converted, the %1 code is unchanged: %2").arg(Project::languageLabel(oldLang), r.error.section(QLatin1Char('\n'), 0, 0)), true);
        return false;
    }
    m_undoConvert.valid = true;
    m_undoConvert.module = m->name;
    m_undoConvert.language = oldLang;
    m_undoConvert.code = m->code;
    m_undoConvert.converted = r.code;
    m->language = language;
    m->code = r.code;
    loadEditor();
    if (r.warnings.isEmpty())
        setNotice(tr("Converted from %1 (Ctrl+Z goes back).").arg(Project::languageLabel(oldLang)), false);
    else
        setNotice(tr("Converted from %1. %n part(s) had no %2 equivalent and are marked TODO in the code (Ctrl+Z goes back).", "", r.warnings.size())
                      .arg(Project::languageLabel(oldLang), Project::languageLabel(language)), true);
    emit modified();
    return true;
}

bool CodePanel::undoConversion()
{
    ScriptModule *m = module();
    if (!m_undoConvert.valid || !m || m->name != m_undoConvert.module || m_editor->toPlainText() != m_undoConvert.converted) return false;
    m->language = m_undoConvert.language;
    m->code = m_undoConvert.code;
    m_undoConvert.valid = false;
    loadEditor();
    setNotice(tr("Back to %1.").arg(Project::languageLabel(m->language)), false);
    emit modified();
    return true;
}

void CodePanel::setNotice(const QString &text, bool warning)
{
    m_notice = text;
    m_hint->setText(text);
    Theme::setRole(m_hint, warning ? QStringLiteral("warn") : QStringLiteral("ok"));
}

bool CodePanel::eventFilter(QObject *obj, QEvent *e)
{
    if (obj == m_editor && e->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(e)->matches(QKeySequence::Undo) && undoConversion())
        return true;
    return QWidget::eventFilter(obj, e);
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
        QLabel *msg = new QLabel(QStringLiteral("<span style='color:%3'>%1</span><br>%2")
                                     .arg(r.errors.join(QStringLiteral("<br>")).toHtmlEscaped(), r.warnings.join(QStringLiteral("<br>")).toHtmlEscaped(), Theme::hex(QStringLiteral("danger"))), &d);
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
        QStringList formEvents = QStringList() << QStringLiteral("load") << QStringLiteral("opened");
        if (!f.isPage()) formEvents << QStringLiteral("closing") << QStringLiteral("closed");
        foreach (const QString &ev, formEvents)
            connect(fm->addAction(fname + '_' + ev), &QAction::triggered, this, [this, fname, ev]() { insertHandler(fname, ev); });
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

void CodePanel::setCodeContext(const QMap<QString, QString> &widgetTypes, const QStringList &forms, const QStringList &tables)
{
    const bool changed = widgetTypes != m_widgetTypes;
    m_widgetTypes = widgetTypes;
    m_editor->setWidgetTypes(widgetTypes);
    m_editor->setNamedItems(forms, tables);
    if (changed) rebuildSnippetTree();
}

void CodePanel::setSnippetPanelVisible(bool on)
{
    m_snippetToggle->setChecked(on);
    m_snippetPanel->setVisible(on);
}

bool CodePanel::snippetPanelVisible() const
{
    return m_snippetPanel->isVisible();
}

void CodePanel::rebuildSnippetTree()
{
    const QString lang = m_editor->language();
    const QString keep = m_snippetTree->currentItem() ? m_snippetTree->currentItem()->text(1) : QString();
    m_snippetTree->clear();
    QMap<QString, QTreeWidgetItem *> groups;
    const QStringList order = QStringList() << "Handlers" << "Language" << "Dialogs" << "Database" << "Excel" << "Widgets" << "Report" << "Sign-in" << "Code blocks";
    foreach (const QString &g, order) {
        QTreeWidgetItem *gi = new QTreeWidgetItem(m_snippetTree, QStringList() << tr(qPrintable(g)));
        QFont f = gi->font(0);
        f.setBold(true);
        gi->setFont(0, f);
        gi->setFirstColumnSpanned(true);
        groups.insert(g, gi);
    }
    QList<CodeSnippet> all;
    for (QMap<QString, QString>::const_iterator it = m_widgetTypes.constBegin(); it != m_widgetTypes.constEnd(); ++it)
        all += Snippets::forWidget(lang, it.key(), it.value());
    all += Snippets::library(lang);
    QTreeWidgetItem *select = 0;
    foreach (const CodeSnippet &s, all) {
        QTreeWidgetItem *g = groups.value(s.category);
        if (!g) { g = new QTreeWidgetItem(m_snippetTree, QStringList() << s.category); groups.insert(s.category, g); }
        QTreeWidgetItem *it = new QTreeWidgetItem(g, QStringList() << s.title << s.prefix);
        it->setData(0, Qt::UserRole, s.body);
        it->setData(0, Qt::UserRole + 1, s.description);
        it->setData(0, Qt::UserRole + 2, s.category);
        it->setToolTip(0, s.description);
        if (s.prefix == keep) select = it;
    }
    foreach (QTreeWidgetItem *g, groups) {
        if (!g->childCount()) delete g;
        else g->setExpanded(g->text(0) != tr("Code blocks") && g->text(0) != tr("Handlers"));
    }
    filterSnippets(m_snippetSearch->text());
    if (!select) {
        // show the first language snippet so the preview is never empty
        for (int i = 0; i < m_snippetTree->topLevelItemCount() && !select; ++i)
            if (m_snippetTree->topLevelItem(i)->isExpanded() && m_snippetTree->topLevelItem(i)->childCount())
                select = m_snippetTree->topLevelItem(i)->child(0);
    }
    if (select) m_snippetTree->setCurrentItem(select);
    else snippetChosen(0);
}

void CodePanel::filterSnippets(const QString &text)
{
    const QString t = text.trimmed();
    for (int i = 0; i < m_snippetTree->topLevelItemCount(); ++i) {
        QTreeWidgetItem *g = m_snippetTree->topLevelItem(i);
        int shown = 0;
        for (int j = 0; j < g->childCount(); ++j) {
            QTreeWidgetItem *it = g->child(j);
            const bool ok = t.isEmpty() || it->text(0).contains(t, Qt::CaseInsensitive) || it->text(1).contains(t, Qt::CaseInsensitive)
                            || it->data(0, Qt::UserRole + 1).toString().contains(t, Qt::CaseInsensitive)
                            || it->data(0, Qt::UserRole).toString().contains(t, Qt::CaseInsensitive);
            it->setHidden(!ok);
            if (ok) ++shown;
        }
        g->setHidden(shown == 0);
        if (!t.isEmpty() && shown) g->setExpanded(true);
    }
}

void CodePanel::snippetChosen(QTreeWidgetItem *item)
{
    if (!item || !item->parent()) {
        m_snippetInfo->setText(tr("<span style='color:%1'>Pick a snippet to see its code. In the editor: type its prefix and press Tab, "
                                  "or Ctrl+J for the list.</span>").arg(Theme::hex(QStringLiteral("muted"))));
        m_snippetPreview->setLanguage(m_editor->language());
        m_snippetPreview->setPlainText(QString());
        return;
    }
    m_snippetInfo->setText(QStringLiteral("<b>%1</b> &nbsp;<code>%2</code><br>%3")
                               .arg(item->text(0).toHtmlEscaped(), item->text(1).toHtmlEscaped(), item->data(0, Qt::UserRole + 1).toString().toHtmlEscaped()));
    m_snippetPreview->setLanguage(m_editor->language());
    m_snippetPreview->setPlainText(Snippets::plainBody(item->data(0, Qt::UserRole).toString()));
}

void CodePanel::insertChosenSnippet()
{
    QTreeWidgetItem *item = m_snippetTree->currentItem();
    if (!item || !item->parent() || !module()) return;
    const QString body = item->data(0, Qt::UserRole).toString();
    // a snippet of several lines goes on its own line
    QTextCursor c = m_editor->textCursor();
    if (body.contains('\n') && !c.block().text().trimmed().isEmpty()) {
        c.movePosition(QTextCursor::EndOfBlock);
        m_editor->setTextCursor(c);
        m_editor->insertPlainText(QStringLiteral("\n"));
    }
    m_editor->insertSnippet(body);
    m_editor->setFocus();
}

bool CodePanel::insertSnippetByPrefix(const QString &prefix)
{
    QList<QTreeWidgetItem *> found = m_snippetTree->findItems(prefix, Qt::MatchExactly | Qt::MatchRecursive, 1);
    if (found.isEmpty()) return false;
    m_snippetTree->setCurrentItem(found.first());
    insertChosenSnippet();
    return true;
}

QString CodePanel::cursorStatus() const
{
    return m_cursorStatus->text();
}

void CodePanel::updateCursorStatus()
{
    const QTextCursor c = m_editor->textCursor();
    QString s = tr("Ln %1, Col %2").arg(c.blockNumber() + 1).arg(c.positionInBlock() + 1);
    if (c.hasSelection()) s += tr(" (%1 selected)").arg(c.selectionEnd() - c.selectionStart());
    s += QStringLiteral("    ") + tr("Spaces: 4") + QStringLiteral("    ") + Project::languageLabel(m_editor->language());
    m_cursorStatus->setText(s);
}
