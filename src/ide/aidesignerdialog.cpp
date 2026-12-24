#include "theme.h"
#include <QScrollBar>
#include "theme.h"
#include "aidesignerdialog.h"
#include "codeconverter.h"
#include "codeeditor.h"
#include "database.h"
#include "designercanvas.h"
#include "formcode.h"
#include "mainwindow.h"
#include "runtime.h"
#include "widgetfactory.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTextBrowser>
#include <QVBoxLayout>

static QString esc(const QString &s) { return s.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>")); }

AiDesignerDialog::AiDesignerDialog(MainWindow *main, QWidget *parent) : QDialog(parent), m_main(main)
{
    setWindowTitle(tr("Design with AI"));
    setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint | Qt::WindowMinimizeButtonHint);
    resize(1320, 820);
    m_designer = new AppDesigner(main->database(), this);
    m_designer->setProject(&main->project());

    QVBoxLayout *root = new QVBoxLayout(this);

    // ---- top: what to design, which engine
    QHBoxLayout *top = new QHBoxLayout;
    top->addWidget(new QLabel(tr("Design:"), this));
    m_targetBox = new QComboBox(this);
    m_targetBox->setMinimumWidth(240);
    m_targetBox->setToolTip(tr("Make a new form, or change one of the forms of your app"));
    top->addWidget(m_targetBox);
    top->addSpacing(16);
    m_engineLabel = new QLabel(this);
    m_engineLabel->setWordWrap(true);
    m_engineLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    top->addWidget(m_engineLabel, 1);
    m_useModel = new QCheckBox(tr("Use the AI model"), this);
    m_useModel->setToolTip(tr("Off: the built-in designer answers at once (it understands common requests, no AI model needed)"));
    top->addWidget(m_useModel);
    root->addLayout(top);

    QSplitter *split = new QSplitter(Qt::Horizontal, this);
    root->addWidget(split, 1);

    // ---- left: the conversation
    QWidget *left = new QWidget(split);
    QVBoxLayout *ll = new QVBoxLayout(left);
    ll->setContentsMargins(0, 0, 0, 0);
    m_chat = new QTextBrowser(left);
    m_chat->setOpenExternalLinks(false);
    connect(Theme::instance(), &Theme::changed, this, [this]() { renderChat(); });
    ll->addWidget(m_chat, 1);
    m_examples = new QWidget(left);
    m_examplesLayout = new QVBoxLayout(m_examples);
    m_examplesLayout->setContentsMargins(0, 0, 0, 0);
    m_examplesLayout->setSpacing(3);
    ll->addWidget(m_examples);
    m_input = new QPlainTextEdit(left);
    m_input->setPlaceholderText(tr("Describe the form in your own words, e.g. \"a form to add new customers with name, city and phone, "
                                   "and a list of them below\". Spelling mistakes are fine. (Ctrl+Enter sends)"));
    m_input->setMaximumHeight(90);
    ll->addWidget(m_input);
    QHBoxLayout *sendRow = new QHBoxLayout;
    m_status = new QLabel(left);
    m_status->setWordWrap(true);
    Theme::setRole(m_status, QStringLiteral("muted"));
    sendRow->addWidget(m_status, 1);
    m_undoStep = new QPushButton(tr("Undo last change"), left);
    m_undoStep->setToolTip(tr("Go back to the form before your last request"));
    QPushButton *restart = new QPushButton(tr("Start over"), left);
    m_send = new QPushButton(tr("Send"), left);
    m_send->setDefault(true);
    sendRow->addWidget(m_undoStep);
    sendRow->addWidget(restart);
    sendRow->addWidget(m_send);
    ll->addLayout(sendRow);

    // ---- right: preview, explanation, code
    m_tabs = new QTabWidget(split);
    m_previewPage = new QWidget(m_tabs);
    QVBoxLayout *pl = new QVBoxLayout(m_previewPage);
    pl->setContentsMargins(0, 0, 0, 0);
    QLabel *empty = new QLabel(tr("The preview of your form appears here, with your real data."), m_previewPage);
    empty->setAlignment(Qt::AlignCenter);
    empty->setObjectName(QStringLiteral("emptyPreview"));
    pl->addWidget(empty);
    m_tabs->addTab(m_previewPage, tr("Preview"));
    m_explain = new QTextBrowser(m_tabs);
    m_tabs->addTab(m_explain, tr("What it does"));
    QWidget *codePage = new QWidget(m_tabs);
    QVBoxLayout *cl = new QVBoxLayout(codePage);
    cl->setContentsMargins(4, 4, 4, 4);
    QHBoxLayout *langRow = new QHBoxLayout;
    langRow->addWidget(new QLabel(tr("Language of the code:"), codePage));
    m_language = new QComboBox(codePage);
    foreach (const QString &l, Project::languages()) m_language->addItem(Project::languageLabel(l), l);
    langRow->addWidget(m_language);
    langRow->addStretch(1);
    cl->addLayout(langRow);
    m_code = new CodeEditor(codePage);
    m_code->setReadOnly(true);
    cl->addWidget(m_code, 1);
    m_tabs->addTab(codePage, tr("Code"));
    m_layoutCode = new QPlainTextEdit(m_tabs);
    m_layoutCode->setReadOnly(true);
    QFont mono(QStringLiteral("Consolas"));
    mono.setStyleHint(QFont::TypeWriter);
    m_layoutCode->setFont(mono);
    m_tabs->addTab(m_layoutCode, tr("Layout code"));
    split->addWidget(left);
    split->addWidget(m_tabs);
    split->setStretchFactor(0, 2);
    split->setStretchFactor(1, 3);
    split->setSizes(QList<int>() << 470 << 830);

    // ---- bottom
    QHBoxLayout *bottom = new QHBoxLayout;
    m_undoApplied = new QPushButton(tr("Undo applied design"), this);
    m_undoApplied->setToolTip(tr("Puts the forms and code back as they were before the last design was applied"));
    bottom->addWidget(m_undoApplied);
    bottom->addStretch(1);
    m_tryIt = new QPushButton(tr("Try it"), this);
    m_tryIt->setToolTip(tr("Runs the form as an app on a copy of your data, so nothing you type there is kept"));
    m_apply = new QPushButton(tr("Apply to my app"), this);
    m_apply->setToolTip(tr("Adds the form (or replaces the form being changed) and its code to the project. Undo is possible."));
    QPushButton *close = new QPushButton(tr("Close"), this);
    bottom->addWidget(m_tryIt);
    bottom->addWidget(m_apply);
    bottom->addWidget(close);
    root->addLayout(bottom);

    QSettings s;
    setCodeLanguage(s.value(QStringLiteral("aiDesigner/language"), QStringLiteral("javascript")).toString());
    m_useModel->setChecked(s.value(QStringLiteral("aiDesigner/useModel"), true).toBool());

    connect(m_send, &QPushButton::clicked, this, [this]() { send(); });
    connect(restart, &QPushButton::clicked, this, &AiDesignerDialog::startOver);
    connect(m_undoStep, &QPushButton::clicked, this, &AiDesignerDialog::undoStep);
    connect(m_apply, &QPushButton::clicked, this, &AiDesignerDialog::apply);
    connect(m_tryIt, &QPushButton::clicked, this, &AiDesignerDialog::tryIt);
    connect(m_undoApplied, &QPushButton::clicked, this, &AiDesignerDialog::undoApplied);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    connect(m_targetBox, SIGNAL(activated(int)), this, SLOT(targetChosen(int)));
    connect(m_language, SIGNAL(currentIndexChanged(int)), this, SLOT(updateCodeView()));
    connect(m_useModel, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue(QStringLiteral("aiDesigner/useModel"), on);
        m_designer->setUseModel(on);
        refreshSetup();
    });
    connect(m_designer, &AppDesigner::progress, this, [this](const QString &t) { m_status->setText(t); });
    QShortcut *sc = new QShortcut(QKeySequence(Qt::CTRL + Qt::Key_Return), m_input);
    sc->setContext(Qt::WidgetShortcut);
    connect(sc, &QShortcut::activated, this, [this]() { send(); });

    refreshSetup();
    startFor(QString());
}

AiDesignerDialog::~AiDesignerDialog()
{
    if (m_running) m_running->close();
    if (!m_tempDb.isEmpty()) QFile::remove(m_tempDb);
}

QString AiDesignerDialog::codeLanguage() const { return m_language->currentData().toString(); }

void AiDesignerDialog::setCodeLanguage(const QString &language)
{
    int i = m_language->findData(language);
    if (i >= 0) m_language->setCurrentIndex(i);
}

void AiDesignerDialog::refreshSetup()
{
    AiSetup all = AiSetup::detect();
    m_designer->setSetup(all);
    const AiSetup setup = all.forRole(QStringLiteral("designer"));   // the designer model when installed
    m_designer->setUseModel(m_useModel->isChecked());
    m_useModel->setVisible(setup.usable());
    QString text;
    if (setup.usable() && m_useModel->isChecked())
        text = tr("<b>AI model:</b> %1%3, on this PC (no internet).%2").arg(esc(setup.model.name),
                 setup.support == AiSetup::Slow ? tr(" This PC is a bit slow for it, so answers can take a minute.") : QString(),
                 setup.specialized() ? tr(" (trained for designing forms)") : QString());
    else if (setup.usable())
        text = tr("<b>Built-in designer</b> (the AI model is switched off here). It understands common requests and answers at once.");
    else
        text = tr("<b>Built-in designer</b>: it understands common requests (forms to add or edit records, lists, search, filters, "
                  "totals, charts, buttons). %1").arg(esc(setup.message));
    m_engineLabel->setText(text);
}

void AiDesignerDialog::fillTargets(const QString &select)
{
    m_filling = true;
    m_targetBox->clear();
    m_targetBox->addItem(tr("A new form"), QString());
    foreach (const FormModel &f, m_main->project().forms) m_targetBox->addItem(tr("Change the form %1").arg(f.name), f.name);
    int i = m_targetBox->findData(select);
    m_targetBox->setCurrentIndex(i < 0 ? 0 : i);
    m_filling = false;
}

void AiDesignerDialog::fillExamples()
{
    while (QLayoutItem *it = m_examplesLayout->takeAt(0)) { delete it->widget(); delete it; }
    QStringList ex;
    if (m_designer->currentSpec().isEmpty()) ex = AppPlanner::examples(m_main->database());
    else {
        QJsonObject spec = m_designer->currentSpec();
        QString field, chart, filter;
        bool grid = false, search = false;
        foreach (const QJsonValue &v, spec.value(QStringLiteral("items")).toArray()) {
            QJsonObject o = v.toObject();
            QString k = o.value(QStringLiteral("kind")).toString();
            if (k == QLatin1String("field") && field.isEmpty()) field = o.value(QStringLiteral("column")).toString();
            if (k == QLatin1String("chart") && chart.isEmpty()) chart = o.value(QStringLiteral("chartType")).toString();
            if (k == QLatin1String("filter")) filter = o.value(QStringLiteral("column")).toString();
            if (k == QLatin1String("grid")) grid = true;
            if (k == QLatin1String("search")) search = true;
        }
        if (!chart.isEmpty()) ex << (chart == QLatin1String("pie") ? tr("Make the chart a bar chart") : tr("Make the chart a pie chart"));
        else ex << tr("Add a chart");
        if (!field.isEmpty()) ex << tr("Make %1 required").arg(field.toLower().replace(QLatin1Char('_'), QLatin1Char(' ')));
        if (grid && !search) ex << tr("Add a search box");
        if (grid) ex << tr("Add a delete button");
        ex << tr("Add an export to Excel button") << tr("Call it \"My form\"");
        ex = ex.mid(0, 4);
    }
    QLabel *hint = new QLabel(m_designer->currentSpec().isEmpty() ? tr("Ideas (click one, then change the words if you like):")
                                                                   : tr("You can ask for changes, for example:"), m_examples);
    Theme::setRole(hint, QStringLiteral("muted"));
    m_examplesLayout->addWidget(hint);
    foreach (const QString &e, ex) {
        QPushButton *b = new QPushButton(e, m_examples);
        b->setFlat(true);
        Theme::setRole(b, QStringLiteral("link"));
        b->setCursor(Qt::PointingHandCursor);
        connect(b, &QPushButton::clicked, this, [this, e]() { m_input->setPlainText(e); m_input->setFocus(); });
        m_examplesLayout->addWidget(b);
    }
}

void AiDesignerDialog::startFor(const QString &formName)
{
    m_target = formName;
    fillTargets(formName);
    m_result = DesignResult();
    QJsonObject spec;
    if (!formName.isEmpty()) {
        foreach (const ScriptModule &m, m_main->project().scripts)
            if (m.name.compare(AppSpec::moduleName(formName), Qt::CaseInsensitive) == 0) spec = AppSpec::specFromCode(m.code);
        if (spec.isEmpty()) {
            if (const FormModel *f = m_main->project().form(formName)) spec = AppSpec::fromForm(*f);
        }
        if (!spec.isEmpty()) spec[QStringLiteral("formName")] = formName;
    }
    m_designer->setDatabase(m_main->database());
    m_designer->setProject(&m_main->project());
    m_designer->start(spec, formName);
    m_chatHtml.clear();
    addChat(tr("Designer"), formName.isEmpty()
                ? tr("Hello! Tell me what your new form should do, in your own words. I will build it with your data, show you a "
                     "preview, and you can ask for changes until it is right. Nothing changes in your app until you press "
                     "<b>Apply to my app</b>.")
                : tr("Tell me what to change in the form <b>%1</b> (for example \"add a chart of amount by region\"). "
                     "You will see the result before anything changes.").arg(esc(formName)));
    if (!spec.isEmpty()) {
        // show the form as it is now
        AppSpec::Compiled c = AppSpec::compile(spec, m_main->database(), m_main->project(), formName);
        if (c.ok) {
            m_result.ok = false;   // nothing to apply yet
            m_result.compiled = c;
        }
    }
    m_status->clear();
    fillExamples();
    showResult();
}

void AiDesignerDialog::targetChosen(int index)
{
    if (m_filling) return;
    startFor(m_targetBox->itemData(index).toString());
}

void AiDesignerDialog::startOver()
{
    startFor(m_target);
}

void AiDesignerDialog::addChat(const QString &who, const QString &html)
{
    const bool me = who == tr("You");
    m_chatHtml += QStringLiteral("<p style='margin-top:10px'><b style='color:%1'>%2</b><br>%3</p>")
                      .arg(me ? Theme::c(QStringLiteral("accentText")) : Theme::c(QStringLiteral("success")), esc(who), html);
    renderChat();
}

void AiDesignerDialog::renderChat()
{
    m_chat->setHtml(Theme::html(m_chatHtml));
    m_chat->verticalScrollBar()->setValue(m_chat->verticalScrollBar()->maximum());
}

bool AiDesignerDialog::send(const QString &textIn)
{
    if (m_busy) return false;
    QString text = textIn.isEmpty() ? m_input->toPlainText().trimmed() : textIn.trimmed();
    if (text.isEmpty()) return false;
    m_busy = true;
    updateButtons();
    m_input->clear();
    addChat(tr("You"), esc(text));
    m_status->setText(m_designer->modelAvailable() ? tr("Thinking... (the AI model runs on this PC; this can take a little while)") : tr("Working..."));
    QApplication::setOverrideCursor(Qt::BusyCursor);
    QApplication::processEvents();
    DesignResult r = m_designer->request(text);
    QApplication::restoreOverrideCursor();
    m_busy = false;
    QString html = esc(r.reply);
    if (!r.understood.isEmpty()) html += QStringLiteral("<br><span style='color:@@muted@@'>%1</span>").arg(esc(tr("I read: %1").arg(r.understood.join(QStringLiteral(", ")))));
    if (!r.note.isEmpty()) html += QStringLiteral("<br><span style='color:@@warning@@'>%1</span>").arg(esc(r.note));
    if (r.ok && r.engine == QLatin1String("ai") && !r.compiled.summary.isEmpty()) {
        // what was really built (the model's own sentence can promise more)
        html += QStringLiteral("<br><span style='color:@@muted@@'>%1</span><ul style='margin-top:0'>").arg(esc(tr("What the form has now:")));
        foreach (const QString &f, r.compiled.summary) html += QStringLiteral("<li>%1</li>").arg(esc(f));
        html += QStringLiteral("</ul>");
    }
    if (r.ok && !r.compiled.fixes.isEmpty()) {
        html += QStringLiteral("<br><span style='color:@@warning@@'>%1</span><ul style='margin-top:0'>").arg(esc(tr("Good to know:")));
        foreach (const QString &f, r.compiled.fixes) html += QStringLiteral("<li>%1</li>").arg(esc(f));
        html += QStringLiteral("</ul>");
    }
    addChat(r.engine == QLatin1String("ai") ? tr("Designer (AI)") : tr("Designer"), html);
    m_status->setText(r.ok ? (r.seconds >= 1 ? tr("Done in %1 s.").arg(r.seconds, 0, 'f', 0) : tr("Done.")) : QString());
    if (r.ok) {
        m_result = r;
        fillExamples();
        showResult();
    }
    updateButtons();
    return r.ok;
}

void AiDesignerDialog::undoStep()
{
    if (!m_designer->undoLast()) return;
    QJsonObject spec = m_designer->currentSpec();
    m_result = DesignResult();
    if (!spec.isEmpty()) {
        m_result.compiled = AppSpec::compile(spec, m_main->database(), m_main->project(), m_target);
        m_result.ok = m_result.compiled.ok && !m_designer->history().isEmpty();
    }
    addChat(tr("Designer"), tr("I went back one step."));
    fillExamples();
    showResult();
}

void AiDesignerDialog::showResult()
{
    const AppSpec::Compiled &c = m_result.compiled;
    // preview with live data
    delete m_canvas;
    m_canvas = 0;
    QLabel *empty = m_previewPage->findChild<QLabel *>(QStringLiteral("emptyPreview"));
    if (c.form.widgets.isEmpty()) {
        if (empty) empty->show();
    } else {
        if (empty) empty->hide();
        m_preview = Project();
        m_preview.forms.clear();
        m_preview.forms << c.form;
        m_canvas = new DesignerCanvas(&m_preview, c.form.name, m_main->database(), m_previewPage);
        m_canvas->setGridVisible(false);
        m_canvas->widget()->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_canvas->setFocusPolicy(Qt::NoFocus);
        m_previewPage->layout()->addWidget(m_canvas);
    }
    // explanation
    QString html;
    if (!c.form.widgets.isEmpty()) {
        html += tr("<h3>%1</h3><p>Form <b>%2</b>, %3 widgets.</p>").arg(esc(c.form.title), esc(c.form.name)).arg(c.form.widgets.size());
        html += QStringLiteral("<ul>");
        foreach (const QString &s, c.summary) html += QStringLiteral("<li>%1</li>").arg(esc(s));
        html += QStringLiteral("</ul>");
        if (!c.fixes.isEmpty()) {
            html += tr("<p><b>Corrected or left out:</b></p><ul>");
            foreach (const QString &f, c.fixes) html += QStringLiteral("<li>%1</li>").arg(esc(f));
            html += QStringLiteral("</ul>");
        }
        html += tr("<p style='color:%1'>Everything is checked against your tables and columns, so the form works. "
                   "After applying you can still move and change every widget in the designer.</p>").arg(Theme::hex(QStringLiteral("muted")));
    }
    m_explain->setHtml(html);
    m_layoutCode->setPlainText(c.form.widgets.isEmpty() ? QString() : FormCode::generate(c.form));
    updateCodeView();
    updateButtons();
}

void AiDesignerDialog::updateCodeView()
{
    QString lang = codeLanguage();
    QSettings().setValue(QStringLiteral("aiDesigner/language"), lang);
    const QString js = m_result.compiled.code;
    m_code->setLanguage(lang);
    if (js.isEmpty() || lang == QLatin1String("javascript")) { m_code->setPlainText(js); return; }
    CodeConverter::Result r = CodeConverter::convert(js, QStringLiteral("javascript"), lang, m_main->project().widgetNames(),
                                                     AppSpec::moduleName(m_result.compiled.form.name));
    m_code->setPlainText(r.ok ? r.code : js);
}

void AiDesignerDialog::updateButtons()
{
    const bool have = m_result.ok && !m_result.compiled.form.widgets.isEmpty();
    m_apply->setEnabled(have && !m_busy);
    m_tryIt->setEnabled(!m_result.compiled.form.widgets.isEmpty() && !m_busy);
    m_send->setEnabled(!m_busy);
    m_undoStep->setEnabled(!m_designer->history().isEmpty() && !m_busy);
    m_undoApplied->setEnabled(m_main->canUndoAiDesign() && !m_busy);
}

bool AiDesignerDialog::apply()
{
    if (!m_result.ok) return false;
    QString err;
    if (!m_main->applyAiDesign(m_result.compiled, codeLanguage(), m_target, &err)) {
        QMessageBox::warning(this, windowTitle(), err);
        return false;
    }
    const QString name = m_result.compiled.form.name;
    addChat(tr("Designer"), tr("Applied: the form <b>%1</b> is now in your app%2. Press F5 to run the app. You can keep asking for changes; "
                               "<b>Undo applied design</b> puts everything back.")
                                .arg(esc(name), m_result.compiled.code.contains(QLatin1String("function"))
                                                    ? tr(" with its code in the module <b>%1</b>").arg(esc(AppSpec::moduleName(name))) : QString()));
    // later requests change the applied form
    m_target = name;
    fillTargets(name);
    m_designer->start(m_result.compiled.spec, name);
    m_result.ok = false;
    updateButtons();
    return true;
}

bool AiDesignerDialog::undoApplied()
{
    if (!m_main->undoAiDesign()) return false;
    addChat(tr("Designer"), tr("I put your forms and code back as they were before the last applied design."));
    startFor(m_main->project().form(m_target) ? m_target : QString());
    return true;
}

RuntimeWindow *AiDesignerDialog::tryIt()
{
    const AppSpec::Compiled &c = m_result.compiled;
    if (c.form.widgets.isEmpty()) return 0;
    if (m_running) m_running->close();
    // the app with this form, on a copy of the data
    Project p = m_main->project();
    for (int i = p.forms.size() - 1; i >= 0; --i)
        if (p.forms.at(i).name.compare(m_target, Qt::CaseInsensitive) == 0 || p.forms.at(i).name.compare(c.form.name, Qt::CaseInsensitive) == 0)
            p.forms.removeAt(i);
    p.forms.prepend(c.form);
    p.forms.first().opensAs = QStringLiteral("page");      // a dialog fills the window while it is tried
    p.startForm = c.form.name;
    // try the new form itself; a login form is tried as the app's sign-in screen
    p.loginRequired = false;
    p.loginForm.clear();
    foreach (const WidgetItem &w, c.form.widgets)
        if (w.type == QLatin1String("LoginPanel")) { p.loginRequired = true; p.loginForm = c.form.name; }
    for (int i = p.scripts.size() - 1; i >= 0; --i)
        if (p.scripts.at(i).name.compare(AppSpec::moduleName(c.form.name), Qt::CaseInsensitive) == 0 ||
            (!m_target.isEmpty() && p.scripts.at(i).name.compare(AppSpec::moduleName(m_target), Qt::CaseInsensitive) == 0))
            p.scripts.removeAt(i);
    ScriptModule m;
    m.name = AppSpec::moduleName(c.form.name);
    m.language = QStringLiteral("javascript");
    m.code = c.code;
    p.scripts << m;
    if (!m_tempDb.isEmpty()) QFile::remove(m_tempDb);
    m_tempDb = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).filePath(QStringLiteral("sgab_try_%1.db").arg(Project::newId()));
    QString src = m_main->database()->path();
    if (!src.isEmpty() && src != QLatin1String(":memory:")) QFile::copy(src, m_tempDb);
    p.setDatabasePath(m_tempDb);
    AppRuntime *rt = new AppRuntime(p);
    QString err;
    if (!rt->start(&err)) {
        delete rt;
        QMessageBox::warning(this, windowTitle(), tr("The form could not start: %1").arg(err));
        return 0;
    }
    RuntimeWindow *w = new RuntimeWindow(rt);
    w->setWindowTitle(tr("Trying %1 (on a copy of your data)").arg(c.form.title));
    m_running = w;
    w->show();
    w->raise();
    return w;
}
