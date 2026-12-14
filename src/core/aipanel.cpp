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
    QLabel *sub = new QLabel(tr("offline, answers only from your data"), this);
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
    m_chat = new QTextBrowser(split);
    m_chat->setOpenExternalLinks(false);
    connect(Theme::instance(), &Theme::changed, this, [this]() { updateStatus(); m_chat->setHtml(Theme::html(m_html)); });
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
    m_input->setPlaceholderText(tr("Ask about your data, e.g. \"total amount by region\" (spelling mistakes are fine)"));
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
    if (m_db) disconnect(m_db, 0, this, 0);
    m_db = db;
    m_assistant->setDatabase(db);
    if (db) connect(db, SIGNAL(dataChanged(QString)), this, SLOT(onDataChanged()));
    updateSuggestions();
}

void AiPanel::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    const int cols = width() >= 1100 ? 4 : 2;
    if (isVisible() && cols != m_chipCols) updateSuggestions();
}

void AiPanel::onDataChanged()
{
    m_suggestions.clear();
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
    const AiSetup &s = m_assistant->setup();
    QString role, icon;
    switch (s.support) {
    case AiSetup::Ready: role = QStringLiteral("banner-ok"); icon = QStringLiteral("&#10004;"); break;
    case AiSetup::Slow: role = QStringLiteral("banner-warn"); icon = QStringLiteral("&#9888;"); break;
    default: role = QStringLiteral("banner-error"); icon = QStringLiteral("&#9888;"); break;
    }
    Theme::setRole(m_status, role);
    m_status->setText(QStringLiteral("%1 %2<br><span style='color:%4'>This PC: %3</span>").arg(icon, esc(s.message), esc(s.hw.describe()), Theme::hex(QStringLiteral("muted"))));
    const bool usable = s.usable();
    m_input->setEnabled(usable && !m_busy);
    m_ask->setEnabled(usable && !m_busy);
    m_chips->setEnabled(usable && !m_busy);
}

void AiPanel::updateSuggestions()
{
    QLayoutItem *it;
    while ((it = m_chipLayout->takeAt(0)) != 0) {
        delete it->widget();
        delete it;
    }
    QLabel *try_ = new QLabel(tr("Try:"), m_chips);
    Theme::setRole(try_, QStringLiteral("muted"));
    m_chipLayout->addWidget(try_, 0, 0);
    int n = 0;
    if (m_suggestions.isEmpty()) m_suggestions = m_assistant->suggestions();
    const int cols = width() >= 1100 ? 4 : 2;
    const int chipW = qMax(120, (width() - 80) / cols - 12);
    foreach (const QString &q, m_suggestions) {
        QPushButton *b = new QPushButton(fontMetrics().elidedText(q, Qt::ElideRight, chipW - 20), m_chips);
        b->setToolTip(q);
        b->setCursor(Qt::PointingHandCursor);
        Theme::setRole(b, QStringLiteral("chip"));
        connect(b, &QPushButton::clicked, this, [this, q]() { m_input->setText(q); ask(); });
        m_chipLayout->addWidget(b, n / cols, 1 + n % cols);   // fewer per row in a narrow panel
        ++n;
    }
    m_chipLayout->setColumnStretch(cols + 1, 1);
    m_chipCols = cols;
}

void AiPanel::buildSettingsMenu()
{
    QMenu *m = m_settings->menu();
    m->clear();
    QAction *on = m->addAction(tr("AI assistant turned on"));
    on->setCheckable(true);
    on->setChecked(AiSetup::userEnabled());
    connect(on, &QAction::toggled, this, [this](bool v) { AiSetup::setUserEnabled(v); if (!v) AiEngine::shared()->stop(); refreshSetup(); });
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
    m_html = QStringLiteral("<div style='color:@@muted@@'>%1</div>")
                 .arg(tr("Ask a question about the imported Excel data in your own words. The assistant runs on this PC without internet. "
                         "It turns your question into a query, runs it on your data and explains the result; every number it shows comes "
                         "from your data. It only answers questions about this data."));
    m_chat->setHtml(Theme::html(m_html));
    m_table->clear();
    m_table->setRowCount(0);
    m_table->setColumnCount(0);
}

void AiPanel::appendHtml(const QString &html)
{
    m_html += html;
    m_chat->setHtml(Theme::html(m_html));
    m_chat->verticalScrollBar()->setValue(m_chat->verticalScrollBar()->maximum());
}

void AiPanel::ask()
{
    if (m_busy) return;
    const QString q = m_input->text().trimmed();
    if (q.isEmpty()) return;
    askNow(q);
}

AiAnswer AiPanel::askNow(const QString &question)
{
    m_input->setText(question);
    appendHtml(QStringLiteral("<table width='100%' cellspacing='0' cellpadding='0' style='margin-top:12px'><tr><td width='30%'></td>"
                              "<td align='right'><table cellpadding='8' cellspacing='0' style='background:@@accent@@'><tr><td>"
                              "<span style='color:@@onAccent@@'><b>%1</b></span></td></tr></table></td></tr></table>").arg(esc(question)));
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
    QString h;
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
    h += esc(a.text).replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    if (!a.note.isEmpty()) h += QStringLiteral("<br><span style='color:@@muted@@'>%1</span>").arg(esc(a.note));
    QStringList meta;
    if (a.status == AiAnswer::Answered && a.verified) meta << tr("&#10004; numbers checked against your data");
    if (a.status == AiAnswer::Answered && !a.result.rows.isEmpty()) meta << tr("%1 row(s) below").arg(a.result.rows.size());
    if (a.seconds > 0) meta << tr("%1 s").arg(QString::number(a.seconds, 'f', 1));
    if (!meta.isEmpty()) h += QStringLiteral("<br><span style='color:@@success@@; font-size:8pt'>%1</span>").arg(meta.join(QStringLiteral(" &middot; ")));
    if (!a.sql.isEmpty())
        h += QStringLiteral("<pre style='color:@@muted@@; font-size:8pt; margin-top:4px'>%1</pre>").arg(esc(a.sql));
    h += QStringLiteral("</td></tr></table>");
    appendHtml(h);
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
    for (int i = 0; i < r.rows.size(); ++i)
        for (int c = 0; c < r.columns.size(); ++c) {
            const QVariant v = r.rows.at(i).value(c);
            QTableWidgetItem *it = new QTableWidgetItem(AiText::formatValue(v));
            if (v.type() == QVariant::Double || v.type() == QVariant::Int || v.type() == QVariant::LongLong)
                it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_table->setItem(i, c, it);
        }
    m_table->resizeColumnsToContents();
    for (int c = 0; c < m_table->columnCount(); ++c)
        if (m_table->columnWidth(c) > 420) m_table->setColumnWidth(c, 420);
}
