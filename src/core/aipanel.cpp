#include "theme.h"
#include "aipanel.h"
#include "analyzer.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QSplitter>
#include <QTableWidget>
#include <QTextBrowser>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

static QString esc(const QString &s) { return Analyzer::htmlEscape(s); }

AiPanel::AiPanel(Database *db, QWidget *parent) : QWidget(parent), m_db(db)
{
    m_assistant = new AiAssistant(db, this);
    connect(m_assistant, SIGNAL(progress(QString)), this, SLOT(onProgress(QString)));
    connect(AiEngine::shared(), SIGNAL(status(QString)), this, SLOT(onProgress(QString)));

    QVBoxLayout *l = new QVBoxLayout(this);
    l->setContentsMargins(8, 8, 8, 8);
    l->setSpacing(6);

    QHBoxLayout *head = new QHBoxLayout;
    QLabel *title = new QLabel(tr("<b style='font-size:13pt'>AI data assistant</b>"), this);
    m_title = title;
    QLabel *sub = new QLabel(tr("offline, works only with this app's data"), this);
    Theme::setRole(sub, QStringLiteral("muted"));
    head->addWidget(title);
    head->addSpacing(8);
    head->addWidget(sub);
    head->addStretch(1);
    m_settings = new QToolButton(this);
    m_settings->setText(tr("AI settings"));
    m_settings->setPopupMode(QToolButton::InstantPopup);
    m_settings->setMenu(new QMenu(m_settings));
    connect(m_settings->menu(), &QMenu::aboutToShow, this, [this]() { buildSettingsMenu(); });
    head->addWidget(m_settings);
    l->addLayout(head);

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    m_status->setTextFormat(Qt::RichText);
    l->addWidget(m_status);

    QSplitter *split = new QSplitter(Qt::Vertical, this);
    m_split = split;
    m_chat = new QTextBrowser(split);
    m_chat->setOpenExternalLinks(false);
    m_chat->setOpenLinks(false);
    connect(m_chat, &QTextBrowser::anchorClicked, this, &AiPanel::onLink);
    connect(Theme::instance(), &Theme::changed, this, [this]() { updateStatus(); m_chat->setHtml(Theme::html(m_html, darkTokens())); });
    m_table = new QTableWidget(split);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->setDefaultSectionSize(22);
    split->addWidget(m_chat);
    split->addWidget(m_table);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    l->addWidget(split, 1);

    m_chips = new QWidget(this);
    m_chipLayout = new QGridLayout(m_chips);
    m_chipLayout->setHorizontalSpacing(6);
    m_chipLayout->setVerticalSpacing(4);
    m_chipLayout->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_chips);

    m_progress = new QLabel(this);
    Theme::setRole(m_progress, QStringLiteral("muted"));
    l->addWidget(m_progress);

    QHBoxLayout *in = new QHBoxLayout;
    m_input = new QLineEdit(this);
    m_input->setPlaceholderText(tr("Pick an action above, or ask about your data, e.g. \"total amount by region\""));
    m_input->setClearButtonEnabled(true);
    m_ask = new QPushButton(tr("Ask"), this);
    m_ask->setDefault(true);
    QPushButton *clear = new QPushButton(tr("Clear"), this);
    in->addWidget(m_input, 1);
    in->addWidget(m_ask);
    in->addWidget(clear);
    l->addLayout(in);
    connect(m_input, SIGNAL(returnPressed()), this, SLOT(ask()));
    connect(m_ask, SIGNAL(clicked()), this, SLOT(ask()));
    connect(clear, SIGNAL(clicked()), this, SLOT(clearChat()));

    if (db) connect(db, SIGNAL(dataChanged(QString)), this, SLOT(onDataChanged()));
    refreshSetup();
    clearChat();
}

void AiPanel::setDatabase(Database *db)
{
    m_suggestions.clear();
    m_actionsValid = false;
    if (m_db) disconnect(m_db, 0, this, 0);
    m_db = db;
    m_assistant->setDatabase(db);
    if (db) connect(db, SIGNAL(dataChanged(QString)), this, SLOT(onDataChanged()));
    updateStatus();
    updateSuggestions();
    clearChat();
}

void AiPanel::setScope(const QStringList &tables)
{
    m_assistant->setScope(tables);
    m_suggestions.clear();
    m_actionsValid = false;
    updateSuggestions();
    clearChat();
}

void AiPanel::setTitle(const QString &title)
{
    m_title->setText(QStringLiteral("<b style='font-size:13pt'>%1</b>").arg(esc(title.isEmpty() ? tr("AI data assistant") : title)));
}

void AiPanel::setResultTableVisible(bool on) { m_table->setVisible(on); }

bool AiPanel::darkTokens() const
{
    // on a form of an app (the AI Assistant widget) the colours of the form are used: forms stay light
    for (QWidget *p = parentWidget(); p; p = p->parentWidget())
        if (p->property("sgabForm").toBool()) return false;
    return Theme::isDark();
}

bool AiPanel::actionsAvailable() const
{
    // the actions are computed from SQL, so they work on weak PCs and without the AI pack too;
    // only when the user turned the assistant off are they not offered
    return m_db && m_db->isOpen() && m_assistant->setup().support != AiSetup::Disabled && !m_busy;
}

void AiPanel::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    const int cols = width() >= 1100 ? 4 : (width() >= 520 ? 3 : 2);
    if (isVisible() && cols != m_chipCols) updateSuggestions();
}

void AiPanel::onDataChanged()
{
    m_suggestions.clear();
    m_actionsValid = false;
    m_assistant->invalidateCatalog();
    if (isVisible()) updateSuggestions();
}

void AiPanel::refreshSetup()
{
    m_assistant->setSetup(AiSetup::detect());
    updateStatus();
    updateSuggestions();
}

void AiPanel::updateStatus()
{
    const AiSetup s = m_assistant->runSetup();   // the analyst model when installed, else the general model
    QString role, icon;
    switch (s.support) {
    case AiSetup::Ready: role = QStringLiteral("banner-ok"); icon = QStringLiteral("&#10004;"); break;
    case AiSetup::Slow: role = QStringLiteral("banner-warn"); icon = QStringLiteral("&#9888;"); break;
    case AiSetup::Disabled: role = QStringLiteral("banner-error"); icon = QStringLiteral("&#9888;"); break;
    default: role = QStringLiteral("banner-warn"); icon = QStringLiteral("&#9888;"); break;
    }
    Theme::setRole(m_status, role);
    QString message = esc(s.message);
    if (!s.usable() && s.support != AiSetup::Disabled)
        message += QStringLiteral(" <b>%1</b>").arg(tr("The suggested actions below still work (they are computed from your data); typed questions need the AI model."));
    m_status->setText(QStringLiteral("%1 %2<br><span style='color:%4'>This PC: %3</span>").arg(icon, message, esc(s.hw.describe()), darkTokens() ? Theme::hex(QStringLiteral("muted")) : Theme::lightColor(QStringLiteral("muted")).name()));
    const bool usable = s.usable();
    m_input->setEnabled(usable && !m_busy);
    m_ask->setEnabled(usable && !m_busy);
    m_chips->setEnabled(actionsAvailable());
}

void AiPanel::updateSuggestions()
{
    QLayoutItem *it;
    while ((it = m_chipLayout->takeAt(0)) != 0) {
        delete it->widget();
        delete it;
    }
    if (!m_actionsValid) {
        m_actions = m_assistant->actions();
        m_actionsValid = true;
    }
    if (m_suggestions.isEmpty()) m_suggestions = m_assistant->suggestions();
    QLabel *head = new QLabel(tr("Suggested actions:"), m_chips);
    Theme::setRole(head, QStringLiteral("muted"));
    const int cols = width() >= 1100 ? 4 : (width() >= 520 ? 3 : 2);
    m_chipLayout->addWidget(head, 0, 0, 1, cols);
    const int chipW = qMax(110, (width() - 40) / cols - 8);
    const int shown = qMin(m_actions.size(), cols * 2 - 1);   // two rows, the last place is "More"
    for (int n = 0; n < shown; ++n) {
        const AiAction a = m_actions.at(n);
        QPushButton *b = new QPushButton(fontMetrics().elidedText(a.label, Qt::ElideRight, chipW - 20), m_chips);
        b->setToolTip(a.hint);
        b->setCursor(Qt::PointingHandCursor);
        Theme::setRole(b, QStringLiteral("chip"));
        connect(b, &QPushButton::clicked, this, [this, a]() { runActionNow(a); });
        m_chipLayout->addWidget(b, 1 + n / cols, n % cols);
    }
    QPushButton *more = new QPushButton(tr("More actions..."), m_chips);
    more->setToolTip(tr("More actions and example questions"));
    more->setCursor(Qt::PointingHandCursor);
    Theme::setRole(more, QStringLiteral("chip"));
    QMenu *menu = new QMenu(more);
    for (int n = shown; n < m_actions.size(); ++n) {
        const AiAction a = m_actions.at(n);
        QAction *act = menu->addAction(a.label);
        act->setToolTip(a.hint);
        connect(act, &QAction::triggered, this, [this, a]() { runActionNow(a); });
    }
    if (!m_suggestions.isEmpty()) {
        if (!menu->isEmpty()) menu->addSeparator();
        QMenu *qs = menu->addMenu(tr("Example questions"));
        qs->setEnabled(m_assistant->runSetup().usable());
        foreach (const QString &q, m_suggestions) {
            QAction *act = qs->addAction(q);
            connect(act, &QAction::triggered, this, [this, q]() { if (!m_busy) askNow(q); });
        }
    }
    more->setMenu(menu);
    more->setEnabled(!menu->isEmpty());
    m_chipLayout->addWidget(more, 1 + shown / cols, shown % cols);
    for (int c = 0; c < cols; ++c) m_chipLayout->setColumnStretch(c, 1);
    for (int c = cols; c < 5; ++c) m_chipLayout->setColumnStretch(c, 0);
    m_chips->setEnabled(actionsAvailable());
    m_chipCols = cols;
}

QString AiPanel::actionLinks(const QList<AiAction> &actions) const
{
    QStringList links;
    foreach (const AiAction &a, actions)
        links << QStringLiteral("<a href='action:%1' style='color:@@accent@@; text-decoration:none'>&#9656;&nbsp;%2</a>")
                     .arg(QString::fromLatin1(QUrl::toPercentEncoding(a.key())), esc(a.label).replace(QLatin1Char(' '), QStringLiteral("&nbsp;")));
    return links.join(QStringLiteral(" &nbsp;&nbsp; "));
}

void AiPanel::onLink(const QUrl &url)
{
    const QString s = url.toString();
    if (s.startsWith(QLatin1String("action:"))) {
        if (m_busy || !actionsAvailable()) return;
        AiAction a = AiAction::fromKey(QUrl::fromPercentEncoding(s.mid(7).toLatin1()));
        foreach (const AiAction &x, m_actions) if (x.key() == a.key()) a = x;
        if (a.label.isEmpty()) a.label = a.kind;
        runActionNow(a);
    } else if (s.startsWith(QLatin1String("report:"))) {
        const AiAnswer a = m_reports.value(s.mid(7));
        if (!a.html.isEmpty()) emit reportRequested(a.title, a.html);
    }
}

void AiPanel::buildSettingsMenu()
{
    QMenu *m = m_settings->menu();
    m->clear();
    QAction *on = m->addAction(tr("AI assistant turned on"));
    on->setCheckable(true);
    on->setChecked(AiSetup::userEnabled());
    connect(on, &QAction::toggled, this, [this](bool v) { AiSetup::setUserEnabled(v); if (!v) AiEngine::shared()->stop(); refreshSetup(); });
#ifdef SGAB_NO_LLM
    m->addSeparator();
    m->addAction(tr("About the built-in analysis engine..."), this, [this]() {
        QMessageBox::information(this, tr("Built-in analysis engine"),
                                 tr("This edition answers without a language model. Your question is matched to the tables, columns and values "
                                    "of your data (spelling mistakes are fixed), turned into one read-only SQL query and answered from the "
                                    "result, so every number comes from your data.\n\n"
                                    "It understands totals, averages, medians, counts, rankings (top 5, which ... the most), groups (by region, "
                                    "per month, per quarter, by weekday), filters (in the east, over 500, in March 2024, last quarter, not north), "
                                    "comparisons, shares, follow-up questions (\"and in the west?\"), forecasts (trend line with a likely range), "
                                    "correlations, unusual values (IQR rule) and statistics. The suggested actions give full reports, red flags "
                                    "and recommendations. Nothing is downloaded and nothing leaves this PC."));
    });
    return;
#endif
    QMenu *models = m->addMenu(tr("Model"));
    QActionGroup *g = new QActionGroup(models);
    const QString pref = AiSetup::preferredModel();
    QAction *autoA = models->addAction(tr("Automatic (best model for this PC)"));
    autoA->setCheckable(true);
    autoA->setChecked(pref.isEmpty());
    g->addAction(autoA);
    connect(autoA, &QAction::triggered, this, [this]() { AiSetup::setPreferredModel(QString()); refreshSetup(); });
    const AiSetup &s = m_assistant->setup();
    const qint64 ram = s.hw.totalRamMB;
    if (s.analystModel.isValid() || s.designerModel.isValid()) {
        // small models trained for one job each: faster and better at it than a general model of the same size
        QAction *sp = m->addAction(tr("Use the models trained for this app (data assistant, app designer)"));
        sp->setCheckable(true);
        sp->setChecked(AiSetup::specializedEnabled());
        connect(sp, &QAction::toggled, this, [this](bool v) { AiSetup::setSpecializedEnabled(v); AiEngine::shared()->stop(); refreshSetup(); });
        foreach (const AiModelInfo &mi, QList<AiModelInfo>() << s.analystModel << s.designerModel) {
            if (!mi.isValid()) continue;
            QAction *x = models->addAction(tr("%1  (%2 MB, trained for the %3)").arg(mi.name).arg(mi.sizeMB)
                                               .arg(mi.role == QLatin1String("analyst") ? tr("data assistant") : tr("app designer")));
            x->setEnabled(false);
        }
        if (!s.models.isEmpty()) models->addSeparator();
    }
    foreach (const AiModelInfo &mi, s.models) {
        QString label = mi.needCores > 1
            ? tr("%1  (%2 MB, needs %3 GB RAM and %4 CPU threads)").arg(mi.name).arg(mi.sizeMB).arg(QString::number(mi.needRamMB / 1024.0, 'f', 1)).arg(mi.needCores)
            : tr("%1  (%2 MB, needs %3 GB RAM)").arg(mi.name).arg(mi.sizeMB).arg(QString::number(mi.needRamMB / 1024.0, 'f', 1));
        if (mi.path == s.model.path && pref.isEmpty()) label += tr("  - chosen for this PC");
        QAction *a = models->addAction(label);
        a->setCheckable(true);
        a->setChecked(!pref.isEmpty() && QFileInfo(pref) == QFileInfo(mi.path));
        a->setEnabled(ram <= 0 || mi.needRamMB <= ram);
        g->addAction(a);
        const QString path = mi.path;
        connect(a, &QAction::triggered, this, [this, path]() { AiSetup::setPreferredModel(path); refreshSetup(); });
    }
    m->addSeparator();
    m->addAction(tr("Check this PC again"), this, SLOT(refreshSetup()));
    m->addAction(tr("Open the AI folder"), this, [this]() {
        QString d = AiSetup::aiPackDir();
        if (d.isEmpty()) d = AiSetup::searchDirs().value(1);
        QDir().mkpath(QDir(d).filePath(QStringLiteral("models")));
        QDesktopServices::openUrl(QUrl::fromLocalFile(d));
    });
    m->addAction(tr("Where the AI pack is looked for..."), this, [this]() {
        QMessageBox::information(this, tr("AI pack"),
                                 tr("The assistant looks for llama-server and .gguf model files in these folders (first found wins):\n\n%1\n\n"
                                    "Models go in the \"models\" sub-folder; a model in parts (name-00001-of-00003.gguf, ...) needs all its parts there. "
                                    "The biggest model this PC runs well (memory, CPU threads) is used automatically, unless you pick one "
                                    "in AI settings > Model. Stronger models (4B for 8 GB PCs, 9B for 16 GB PCs) are in the \"ai-pack\" "
                                    "release of the project on GitHub.")
                                     .arg(QDir::toNativeSeparators(AiSetup::searchDirs().join(QLatin1Char('\n')))));
    });
}

void AiPanel::showEvent(QShowEvent *e)
{
    QWidget::showEvent(e);
    updateStatus();
    m_chat->setHtml(Theme::html(m_html, darkTokens()));   // now that it is placed: a form's colours or the app's
    updateSuggestions();
    // Tell the user once (per PC) when it is too weak for the AI assistant.
    const AiSetup &s = m_assistant->setup();
    if (!m_warned && m_popups && s.support == AiSetup::TooWeak) {
        m_warned = true;
        QSettings st;
        if (!st.value(QStringLiteral("ai/weakWarned")).toBool()) {
            st.setValue(QStringLiteral("ai/weakWarned"), true);
            QMessageBox::warning(this, tr("AI assistant"), s.message);
        }
    }
}

void AiPanel::onProgress(const QString &text) { m_progress->setText(text); }

void AiPanel::setBusy(bool busy)
{
    m_busy = busy;
    if (busy) QApplication::setOverrideCursor(Qt::BusyCursor);
    else QApplication::restoreOverrideCursor();
    updateStatus();
    if (!busy) m_progress->clear();
}

void AiPanel::clearChat()
{
    m_reports.clear();
    m_html = QStringLiteral("<div style='color:@@muted@@'>%1</div>")
                 .arg(tr("I work on this PC without internet and only with the data of this app. Every number I show comes from your data."));
    if (!m_actionsValid && m_db) { m_actions = m_assistant->actions(); m_actionsValid = true; }
    if (!m_actions.isEmpty()) {
        QStringList tables = m_assistant->catalog().tables;
        m_html += QStringLiteral("<p style='margin-top:8px'>%1</p><p>%2</p><div style='color:@@muted@@'>%3</div>")
                      .arg(tr("I looked at your data (%1). Pick what you need, no typing required:").arg(esc(tables.join(QStringLiteral(", ")))),
                           actionLinks(m_actions.mid(0, 7)),
                           tr("You can also type a question in your own words (spelling mistakes are fine)."));
    } else {
        m_html += QStringLiteral("<p style='margin-top:8px'>%1</p>").arg(tr("There is no data yet. Import an Excel or CSV file, then pick an action here."));
    }
    m_chat->setHtml(Theme::html(m_html, darkTokens()));
    m_table->clear();
    m_table->setRowCount(0);
    m_table->setColumnCount(0);
}

void AiPanel::appendHtml(const QString &html)
{
    m_html += html;
    m_chat->setHtml(Theme::html(m_html, darkTokens()));
    m_chat->verticalScrollBar()->setValue(m_chat->verticalScrollBar()->maximum());
}

void AiPanel::ask()
{
    if (m_busy) return;
    const QString q = m_input->text().trimmed();
    if (q.isEmpty()) return;
    askNow(q);
}

void AiPanel::addQuestionBubble(const QString &question)
{
    appendHtml(QStringLiteral("<table width='100%' cellspacing='0' cellpadding='0' style='margin-top:12px'><tr><td width='30%'></td>"
                              "<td align='right'><table cellpadding='8' cellspacing='0' style='background:@@accent@@'><tr><td>"
                              "<span style='color:@@onAccent@@'><b>%1</b></span></td></tr></table></td></tr></table>").arg(esc(question)));
}

AiAnswer AiPanel::runActionNow(const AiAction &action)
{
    addQuestionBubble(action.label.isEmpty() ? action.kind : action.label);
    setBusy(true);
    AiAnswer a = m_assistant->runAction(action);
    setBusy(false);
    addAnswer(a);
    return a;
}

AiAnswer AiPanel::askNow(const QString &question)
{
    m_input->setText(question);
    addQuestionBubble(question);
    setBusy(true);
    AiAnswer a = m_assistant->ask(question);
    setBusy(false);
    addAnswer(a);
    m_input->clear();
    m_input->setFocus();
    return a;
}

void AiPanel::addAnswer(const AiAnswer &a)
{
    static int answers = 0;
    const QString anchor = QStringLiteral("answer%1").arg(++answers);
    QString h = QStringLiteral("<a name='%1'></a>").arg(anchor);
    if (!a.understood.isEmpty() && a.understood.compare(a.question, Qt::CaseInsensitive) != 0)
        h += QStringLiteral("<div style='color:@@muted@@; margin-top:6px'>%1 <i>%2</i></div>").arg(tr("Understood as:"), esc(a.understood));
    if (!a.corrections.isEmpty() && a.status != AiAnswer::OffTopic)
        h += QStringLiteral("<div style='color:@@muted@@'>%1 %2</div>").arg(tr("Spelling fixed:"), esc(a.corrections.join(QStringLiteral(", "))));
    // colours as theme tokens, so the conversation is shown again in the other theme
    QString bg = Theme::c(QStringLiteral("successSoft")), border = Theme::c(QStringLiteral("success")), head;
    const QString warnBg = Theme::c(QStringLiteral("warningSoft")), warn = Theme::c(QStringLiteral("warning"));
    switch (a.status) {
    case AiAnswer::Answered: bg = Theme::c(QStringLiteral("surface2")); head = QString(); break;
    case AiAnswer::NoRows: bg = warnBg; border = warn; head = tr("No matching data"); break;
    case AiAnswer::OffTopic: bg = warnBg; border = warn; head = tr("Not a question about your data"); break;
    case AiAnswer::Unanswerable: bg = warnBg; border = warn; head = tr("Cannot be answered from the data"); break;
    case AiAnswer::Clarify: bg = Theme::c(QStringLiteral("accentSoft")); border = Theme::c(QStringLiteral("accent")); head = tr("Please clarify"); break;
    case AiAnswer::NoData: bg = warnBg; border = warn; head = tr("No data"); break;
    default: bg = Theme::c(QStringLiteral("dangerSoft")); border = Theme::c(QStringLiteral("danger")); head = tr("AI assistant problem"); break;
    }
    h += QStringLiteral("<table width='100%' cellpadding='10' cellspacing='0' style='margin-top:4px; background:%1; border-left: 4px solid %2'><tr><td>").arg(bg, border);
    if (!head.isEmpty()) h += QStringLiteral("<b style='color:%1'>&#9888; %2</b><br>").arg(border, esc(head));
    if (!a.html.isEmpty() && a.status == AiAnswer::Answered) h += a.html;
    else h += esc(a.text).replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    if (!a.note.isEmpty()) h += QStringLiteral("<br><span style='color:@@muted@@'>%1</span>").arg(esc(a.note));
    QStringList meta;
    if (a.status == AiAnswer::Answered && a.verified)
        meta << (a.action.isEmpty() ? tr("&#10004; numbers checked against your data") : tr("&#10004; computed from your data"));
    if (a.status == AiAnswer::Answered && !a.result.rows.isEmpty()) meta << tr("%1 row(s) below").arg(a.result.rows.size());
    if (a.seconds > 0) meta << tr("%1 s").arg(QString::number(a.seconds, 'f', 1));
    if (!meta.isEmpty()) h += QStringLiteral("<br><span style='color:@@success@@; font-size:8pt'>%1</span>").arg(meta.join(QStringLiteral(" &middot; ")));
    if (!a.sql.isEmpty())
        h += QStringLiteral("<pre style='color:@@muted@@; font-size:8pt; margin-top:4px'>%1</pre>").arg(esc(a.sql));
    if (!a.html.isEmpty() && a.status == AiAnswer::Answered) {
        const QString id = QString::number(m_reports.size() + 1);
        m_reports.insert(id, a);
        h += QStringLiteral("<p style='margin-top:6px'><a href='report:%1' style='color:@@accent@@'>%2</a></p>").arg(id, tr("Open as a printable report"));
    }
    h += QStringLiteral("</td></tr></table>");
    if (!a.next.isEmpty())
        h += QStringLiteral("<p style='margin-top:6px'><span style='color:@@muted@@'>%1</span> %2</p>").arg(tr("Next:"), actionLinks(a.next));
    appendHtml(h);
    if (!a.html.isEmpty()) m_chat->scrollToAnchor(anchor);   // a long report is read from its top
    showResult(a.result);
    if (a.isAlert()) {
        QApplication::beep();
        if (m_popups && QSettings().value(QStringLiteral("ai/alertPopups"), true).toBool()) {
            QMessageBox box(QMessageBox::Warning, tr("AI assistant"), head + QStringLiteral("\n\n") + a.text, QMessageBox::Ok, this);
            QCheckBox *cb = new QCheckBox(tr("Show these alerts only in the chat"), &box);
            box.setCheckBox(cb);
            box.exec();
            if (cb->isChecked()) QSettings().setValue(QStringLiteral("ai/alertPopups"), false);
        }
    }
}

void AiPanel::showResult(const QueryResult &r)
{
    m_table->clear();
    m_table->setColumnCount(r.columns.size());
    m_table->setRowCount(r.rows.size());
    m_table->setHorizontalHeaderLabels(r.columns);
    // numbers are right-aligned only in columns that hold nothing else (a "Value" column of a report mixes text)
    QVector<bool> numericCol(r.columns.size(), true);
    for (int i = 0; i < r.rows.size(); ++i)
        for (int c = 0; c < r.columns.size(); ++c) {
            const QVariant v = r.rows.at(i).value(c);
            if (!v.isNull() && v.type() != QVariant::Double && v.type() != QVariant::Int && v.type() != QVariant::LongLong) numericCol[c] = false;
        }
    for (int i = 0; i < r.rows.size(); ++i)
        for (int c = 0; c < r.columns.size(); ++c) {
            const QVariant v = r.rows.at(i).value(c);
            QTableWidgetItem *it = new QTableWidgetItem(AiText::formatValue(v));
            if (numericCol.at(c) && (v.type() == QVariant::Double || v.type() == QVariant::Int || v.type() == QVariant::LongLong))
                it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_table->setItem(i, c, it);
        }
    m_table->resizeColumnsToContents();
    for (int c = 0; c < m_table->columnCount(); ++c)
        if (m_table->columnWidth(c) > 420) m_table->setColumnWidth(c, 420);
}
