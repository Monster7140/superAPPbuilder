#include "theme.h"
#include "runtime.h"
#include "aipanel.h"
#include "extrawidgets.h"
#include "modernwidgets.h"
#include <QDateTimeEdit>
#include <QDial>
#include <QTimeEdit>
#include "widgetregistry.h"
#ifndef SGAB_VERSION
#define SGAB_VERSION "1.0.0"
#endif
#include "chartwidget.h"
#include "databinder.h"
#include "importer.h"
#include "scripthost.h"
#include "sheetbuilder.h"
#include "widgetfactory.h"
#include "xlsx.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCalendarWidget>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateEdit>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabBar>
#include <QTableView>
#include <QVBoxLayout>

namespace {
class ClickFilter : public QObject {
public:
    ClickFilter(QObject *parent, const std::function<void()> &cb) : QObject(parent), m_cb(cb) {}
protected:
    bool eventFilter(QObject *o, QEvent *e) override
    {
        if (e->type() == QEvent::MouseButtonRelease) m_cb();
        return QObject::eventFilter(o, e);
    }
private:
    std::function<void()> m_cb;
};
}

AppRuntime::AppRuntime(const Project &project, QObject *parent)
    : QObject(parent), m_project(project), m_db(new Database(this))
{
    m_report.setDatabase(m_db);
    m_report.setTitle(project.name + QStringLiteral(" Report"));
}

AppRuntime::~AppRuntime()
{
    stop();
}

bool AppRuntime::start(QString *error, const QString &databasePath, bool runScripts)
{
    QString dbPath = databasePath.isEmpty() ? m_project.databasePath() : databasePath;
    if (dbPath.isEmpty()) dbPath = QStringLiteral(":memory:");
    if (!m_project.filePath.isEmpty()) WidgetFactory::setBaseDir(QFileInfo(m_project.filePath).absolutePath());
    if (!m_db->open(dbPath)) {
        if (error) *error = QStringLiteral("Cannot open database %1: %2").arg(dbPath, m_db->lastError());
        return false;
    }
    QStringList sheetErrors;
    if (m_db->query(QStringLiteral("SELECT 1 FROM _sgab_sheets LIMIT 1")).ok())
        SheetBuilder::rebuildAll(*m_db, &sheetErrors);   // custom sheets always show the current source data
    m_binder = new DataBinder(m_db, false, this);
    connect(m_binder, &DataBinder::error, this, [this](const QString &e) { reportError(e); });
    buildForms();

    m_scripts = new ScriptHost(this, this);
    connect(m_scripts, SIGNAL(output(QString,bool)), this, SIGNAL(output(QString,bool)));
    connect(m_scripts, &ScriptHost::output, this, [this](const QString &t, bool err) { m_log << (err ? QStringLiteral("ERROR: ") : QString()) + t; });
    foreach (const QString &e, sheetErrors) reportError(QStringLiteral("Custom sheet ") + e);
    if (runScripts) m_scripts->load(m_project.scripts);

    foreach (const FormModel &f, m_project.forms)
        foreach (const WidgetItem &item, f.widgets)
            connectEvents(m_widgets.value(item.name.toLower()), item);
    connect(m_binder, &DataBinder::gridRowSelected, this, [this](QWidget *grid, int row) {
        dispatch(grid->objectName(), QStringLiteral("selected"), QVariantList() << m_binder->gridRow(grid, row));
    });
    connect(m_binder, &DataBinder::gridEdited, this, [this](QWidget *grid) { dispatch(grid->objectName(), QStringLiteral("edited")); });
    connect(m_binder, &DataBinder::navigated, this, [this](QWidget *nav, int row) { dispatch(nav->objectName(), QStringLiteral("moved"), QVariantList() << row); });

    m_currentForm = m_project.startForm.isEmpty() && !m_project.forms.isEmpty() ? m_project.forms.first().name : m_project.startForm;
    m_started = true;
    if (runScripts) {
        dispatch(QStringLiteral("app"), QStringLiteral("start"));
        foreach (const FormModel &f, m_project.forms) dispatch(f.name, QStringLiteral("load"));
    }
    return true;
}

void AppRuntime::stop()
{
    if (!m_started) return;
    m_started = false;
    if (m_scripts) { delete m_scripts; m_scripts = 0; }
    if (m_binder) { m_binder->unbindAll(); delete m_binder; m_binder = 0; }
    for (int i = 0; i < m_forms.size(); ++i) if (m_forms[i].second) delete m_forms[i].second.data();
    m_forms.clear();
    m_widgets.clear();
    m_db->close();
}

void AppRuntime::buildForms()
{
    foreach (const FormModel &f, m_project.forms) {
        QWidget *form = new QWidget;
        form->setObjectName(f.name);
        form->setWindowTitle(f.title);
        form->setMinimumSize(f.width, f.height);
        form->resize(f.width, f.height);
        form->setAutoFillBackground(true);
        Theme::markFormRoot(form, f.background.isEmpty() ? QColor() : QColor(f.background));
        m_forms << qMakePair(f.name, QPointer<QWidget>(form));
        foreach (const WidgetItem &item, f.widgets) {
            QWidget *w = WidgetFactory::create(item, form, false);
            m_widgets.insert(item.name.toLower(), w);
            m_items.insert(item.name.toLower(), item);
            m_binder->bind(w, item);
        }
    }
}

QWidget *AppRuntime::createWidget(const QString &type, const QString &nameIn, const QRect &geometry, const QVariantMap &props,
                                  const QString &formIn, QString *error)
{
    const WidgetType *wt = WidgetRegistry::instance().type(type);
    if (!wt) {
        // accept display names too ("Text Box", "Data Grid")
        foreach (const WidgetType &t, WidgetRegistry::instance().types())
            if (t.displayName.compare(type, Qt::CaseInsensitive) == 0 || t.id.compare(type, Qt::CaseInsensitive) == 0) wt = &t;
    }
    if (!wt) { if (error) *error = QStringLiteral("Unknown widget type '%1'").arg(type); return 0; }
    QString name = nameIn.trimmed();
    if (name.isEmpty()) {
        int n = 1;
        do { name = QStringLiteral("%1%2").arg(wt->id.left(1).toLower() + wt->id.mid(1)).arg(n++); } while (m_widgets.contains(name.toLower()));
    }
    if (m_widgets.contains(name.toLower())) { if (error) *error = QStringLiteral("A widget named '%1' already exists").arg(name); return 0; }
    QString form = formIn.isEmpty() ? m_currentForm : formIn;
    QWidget *parent = this->form(form);
    if (!parent) { if (error) *error = QStringLiteral("No form named '%1'").arg(form); return 0; }
    WidgetItem item;
    item.id = Project::newId();
    item.type = wt->id;
    item.name = name;
    item.props = wt->defaults();
    for (QVariantMap::const_iterator it = props.constBegin(); it != props.constEnd(); ++it) item.props.insert(it.key(), it.value());
    item.geometry = geometry.isValid() ? geometry : QRect(QPoint(16, 16), wt->defaultSize);
    if (geometry.isValid() && (geometry.width() <= 0 || geometry.height() <= 0)) item.geometry.setSize(wt->defaultSize);
    QWidget *w = WidgetFactory::create(item, parent, false);
    m_widgets.insert(name.toLower(), w);
    m_items.insert(name.toLower(), item);
    if (m_binder) m_binder->bind(w, item);
    connectEvents(w, item);
    if (m_scripts) m_scripts->registerWidget(name);
    w->show();
    w->raise();
    return w;
}

bool AppRuntime::removeWidget(const QString &name)
{
    const QString key = name.toLower();
    QPointer<QWidget> w = m_widgets.value(key);
    if (!m_widgets.contains(key)) return false;
    if (m_scripts) m_scripts->unregisterWidget(m_items.value(key).name);
    if (m_binder && w) m_binder->unbind(w.data());
    m_widgets.remove(key);
    m_items.remove(key);
    if (w) w->deleteLater();
    if (w) w->hide();
    return true;
}

bool AppRuntime::setWidgetProperty(const QString &name, const QString &keyIn, const QVariant &value)
{
    const QString lname = name.toLower();
    if (!m_items.contains(lname)) return false;
    WidgetItem &item = m_items[lname];
    QWidget *w = m_widgets.value(lname);
    if (!w) return false;
    const WidgetType *wt = WidgetRegistry::instance().type(item.type);
    QString key = keyIn;
    // case-insensitive match against the designer property names
    if (wt) foreach (const PropDef &p, wt->props) if (p.name.compare(keyIn, Qt::CaseInsensitive) == 0) key = p.name;
    const QString l = key.toLower();
    if (l == QLatin1String("x")) item.geometry.moveLeft(value.toInt());
    else if (l == QLatin1String("y")) item.geometry.moveTop(value.toInt());
    else if (l == QLatin1String("width") || l == QLatin1String("w")) item.geometry.setWidth(qMax(1, value.toInt()));
    else if (l == QLatin1String("height") || l == QLatin1String("h")) item.geometry.setHeight(qMax(1, value.toInt()));
    else if (wt && wt->prop(key)) item.props.insert(key, value);
    else return false;
    const bool visible = w->isVisible() || !w->isHidden();
    WidgetFactory::applyProperties(w, item, false);
    if (!visible && !(wt && wt->prop(key) && key == QLatin1String("visible"))) w->setVisible(false);
    if (key.startsWith(QLatin1String("bind")) || key == QLatin1String("filter") || key == QLatin1String("labelColumn") ||
        key == QLatin1String("valueColumn") || key == QLatin1String("aggregate") || key == QLatin1String("targetGrid") ||
        key == QLatin1String("filePath") || key == QLatin1String("sheet") || key == QLatin1String("rowField") ||
        key == QLatin1String("columnField") || key == QLatin1String("valueField") || key == QLatin1String("groupColumns")) {
        if (m_binder) { m_binder->unbind(w); m_binder->bind(w, item); }
    } else if (m_binder) {
        m_binder->refreshWidget(w);
    }
    return true;
}

void AppRuntime::rememberProperty(const QString &name, const QString &key, const QVariant &value)
{
    const QString lname = name.toLower();
    if (!m_items.contains(lname)) return;
    WidgetItem &item = m_items[lname];
    const WidgetType *wt = WidgetRegistry::instance().type(item.type);
    if (!wt) return;
    if (wt->prop(key)) { item.props.insert(key, value); return; }
    // .value / .text of widgets that keep it under another name (Badge text, Card title...)
    if (key == QLatin1String("value") && wt->prop(QStringLiteral("text"))) item.props.insert(QStringLiteral("text"), value);
    else if ((key == QLatin1String("text") || key == QLatin1String("value")) && wt->prop(QStringLiteral("title"))) item.props.insert(QStringLiteral("title"), value);
    else if (key == QLatin1String("text") && wt->prop(QStringLiteral("value"))) item.props.insert(QStringLiteral("value"), value);
    else if (key == QLatin1String("value") && wt->prop(QStringLiteral("current")) && value.canConvert<int>() && value.type() != QVariant::String)
        item.props.insert(QStringLiteral("current"), value.toInt());
}

QVariant AppRuntime::widgetProperty(const QString &name, const QString &key) const
{
    const QString lname = name.toLower();
    if (!m_items.contains(lname)) return QVariant();
    const WidgetItem &item = m_items[lname];
    QWidget *w = m_widgets.value(lname);
    const QString l = key.toLower();
    QRect g = w ? w->geometry() : item.geometry;
    if (l == QLatin1String("x")) return g.x();
    if (l == QLatin1String("y")) return g.y();
    if (l == QLatin1String("width") || l == QLatin1String("w")) return g.width();
    if (l == QLatin1String("height") || l == QLatin1String("h")) return g.height();
    if (l == QLatin1String("type")) return item.type;
    if (l == QLatin1String("name")) return item.name;
    for (QVariantMap::const_iterator it = item.props.constBegin(); it != item.props.constEnd(); ++it)
        if (it.key().compare(key, Qt::CaseInsensitive) == 0) return it.value();
    const WidgetType *wt = WidgetRegistry::instance().type(item.type);
    if (wt) foreach (const PropDef &p, wt->props) if (p.name.compare(key, Qt::CaseInsensitive) == 0) return p.def;
    return QVariant();
}

void AppRuntime::connectEvents(QWidget *w, const WidgetItem &item)
{
    if (!w) return;
    const QString name = item.name;
    const QString t = item.type;
    if (AiPanel *ai = qobject_cast<AiPanel *>(w)) {
        // the AI Assistant widget: this app's database, limited to the tables the app uses
        QStringList scope;
        foreach (const QString &s, item.prop("dataTables").toString().split(QLatin1Char(','))) if (!s.trimmed().isEmpty()) scope << s.trimmed();
        if (scope.isEmpty()) scope = m_project.dataTables(m_db->tables());
        ai->setDatabase(m_db);
        ai->setScope(scope);
        connect(ai, &AiPanel::reportRequested, this, [this](const QString &title, const QString &html) {
            ReportBuilder rb(m_db);
            rb.setTitle(title);
            rb.html(Theme::html(html));
            showReport(rb);
        });
        return;
    }
    if (QPushButton *b = qobject_cast<QPushButton *>(w)) {
        connect(b, &QPushButton::clicked, this, [this, w, item]() {
            runBuiltinAction(w, item);
            if (item.type == QLatin1String("Button") || item.type == QLatin1String("ReportButton")) dispatch(item.name, QStringLiteral("clicked"));
        });
        return;
    }
    if (ModernFactory::isModern(t)) {
        connectModernEvents(w, name);
        return;
    }
    if (t == QLatin1String("LineEdit") || t == QLatin1String("SearchBox")) {
        QLineEdit *e = static_cast<QLineEdit *>(w);
        connect(e, &QLineEdit::textChanged, this, [this, name](const QString &s) { dispatch(name, QStringLiteral("changed"), QVariantList() << s); });
        connect(e, &QLineEdit::returnPressed, this, [this, name, e]() { dispatch(name, QStringLiteral("entered"), QVariantList() << e->text()); });
    } else if (t == QLatin1String("TextEdit")) {
        QPlainTextEdit *e = static_cast<QPlainTextEdit *>(w);
        connect(e, &QPlainTextEdit::textChanged, this, [this, name, e]() { dispatch(name, QStringLiteral("changed"), QVariantList() << e->toPlainText()); });
    } else if (QSpinBox *s = qobject_cast<QSpinBox *>(w)) {
        connect(s, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), this, [this, name](int v) { dispatch(name, QStringLiteral("changed"), QVariantList() << v); });
    } else if (QDoubleSpinBox *s = qobject_cast<QDoubleSpinBox *>(w)) {
        connect(s, static_cast<void (QDoubleSpinBox::*)(double)>(&QDoubleSpinBox::valueChanged), this, [this, name](double v) { dispatch(name, QStringLiteral("changed"), QVariantList() << v); });
    } else if (qobject_cast<QCheckBox *>(w) || qobject_cast<QRadioButton *>(w)) {
        connect(static_cast<QAbstractButton *>(w), &QAbstractButton::toggled, this, [this, name](bool v) { dispatch(name, QStringLiteral("changed"), QVariantList() << v); });
    } else if (QComboBox *c = qobject_cast<QComboBox *>(w)) {
        connect(c, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this, [this, name, c](int) { dispatch(name, QStringLiteral("changed"), QVariantList() << c->currentText()); });
    } else if (QListWidget *l = qobject_cast<QListWidget *>(w)) {
        connect(l, &QListWidget::currentRowChanged, this, [this, name, l](int row) {
            dispatch(name, QStringLiteral("selected"), QVariantList() << (l->item(row) ? l->item(row)->text() : QString()));
        });
    } else if (QDateEdit *d = qobject_cast<QDateEdit *>(w)) {
        connect(d, &QDateEdit::dateChanged, this, [this, name](const QDate &dt) { dispatch(name, QStringLiteral("changed"), QVariantList() << dt.toString(Qt::ISODate)); });
    } else if (QCalendarWidget *c = qobject_cast<QCalendarWidget *>(w)) {
        connect(c, &QCalendarWidget::selectionChanged, this, [this, name, c]() { dispatch(name, QStringLiteral("changed"), QVariantList() << c->selectedDate().toString(Qt::ISODate)); });
    } else if (QSlider *s = qobject_cast<QSlider *>(w)) {
        connect(s, &QSlider::valueChanged, this, [this, name](int v) { dispatch(name, QStringLiteral("changed"), QVariantList() << v); });
    } else if (ChartWidget *c = qobject_cast<ChartWidget *>(w)) {
        connect(c, &ChartWidget::clicked, this, [this, name](const QString &label, double v) { dispatch(name, QStringLiteral("clicked"), QVariantList() << label << v); });
    } else if (KpiCard *k = qobject_cast<KpiCard *>(w)) {
        connect(k, &KpiCard::clicked, this, [this, name]() { dispatch(name, QStringLiteral("clicked")); });
    } else if (ImageView *iv = qobject_cast<ImageView *>(w)) {
        connect(iv, &ImageView::clicked, this, [this, name]() { dispatch(name, QStringLiteral("clicked")); });
    } else if (TimerWidget *tw = qobject_cast<TimerWidget *>(w)) {
        connect(tw->timer(), &QTimer::timeout, this, [this, name]() { dispatch(name, QStringLiteral("timeout")); });
        if (item.prop("running", false).toBool()) tw->timer()->start();
    } else if (QTimeEdit *te = qobject_cast<QTimeEdit *>(w)) {
        connect(te, &QTimeEdit::timeChanged, this, [this, name](const QTime &tm) { dispatch(name, QStringLiteral("changed"), QVariantList() << tm.toString(QStringLiteral("HH:mm:ss"))); });
    } else if (QDateTimeEdit *de = qobject_cast<QDateTimeEdit *>(w)) {
        connect(de, &QDateTimeEdit::dateTimeChanged, this, [this, name](const QDateTime &dt) { dispatch(name, QStringLiteral("changed"), QVariantList() << dt.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss"))); });
    } else if (QDial *d = qobject_cast<QDial *>(w)) {
        connect(d, &QDial::valueChanged, this, [this, name](int v) { dispatch(name, QStringLiteral("changed"), QVariantList() << v); });
    } else if (SpreadsheetWidget *sw = qobject_cast<SpreadsheetWidget *>(w)) {
        connect(sw, &SpreadsheetWidget::cellEdited, this, [this, name, sw](int sheet, int r, int c, const QVariant &v) {
            dispatch(name, QStringLiteral("changed"), QVariantList() << r << c << v << sw->sheetNames().value(sheet));
        });
        connect(sw, &SpreadsheetWidget::cellSelected, this, [this, name, sw](int sheet, int r, int c, const QVariant &v) {
            dispatch(name, QStringLiteral("selected"), QVariantList() << r << c << v << sw->sheetNames().value(sheet));
        });
        connect(sw, &SpreadsheetWidget::sheetChanged, this, [this, name, sw](int sheet, const QString &) {
            dispatch(name, QStringLiteral("sheetChanged"), QVariantList() << sw->sheetNames().value(sheet) << sheet);
        });
    } else if (PivotTableWidget *pv = qobject_cast<PivotTableWidget *>(w)) {
        connect(pv, &PivotTableWidget::cellPicked, this, [this, name](const QString &rk, const QString &ck, const QVariant &v) {
            dispatch(name, QStringLiteral("selected"), QVariantList() << rk << ck << v);
        });
    } else if (TreeViewWidget *tv = qobject_cast<TreeViewWidget *>(w)) {
        connect(tv, &TreeViewWidget::pathSelected, this, [this, name](const QString &p) { dispatch(name, QStringLiteral("selected"), QVariantList() << p); });
    } else if (GaugeWidget *g = qobject_cast<GaugeWidget *>(w)) {
        connect(g, &GaugeWidget::clicked, this, [this, name]() { dispatch(name, QStringLiteral("clicked")); });
    } else if (FilePicker *fp = qobject_cast<FilePicker *>(w)) {
        connect(fp, &FilePicker::pathChanged, this, [this, name](const QString &p) { dispatch(name, QStringLiteral("changed"), QVariantList() << p); });
        connect(fp, &FilePicker::picked, this, [this, name](const QString &p) { dispatch(name, QStringLiteral("picked"), QVariantList() << p); });
    } else if (HyperlinkLabel *hl = qobject_cast<HyperlinkLabel *>(w)) {
        connect(hl, &HyperlinkLabel::clicked, this, [this, name](const QString &u) { dispatch(name, QStringLiteral("clicked"), QVariantList() << u); });
    } else if (t == QLatin1String("Label")) {
        w->installEventFilter(new ClickFilter(w, [this, name]() { dispatch(name, QStringLiteral("clicked")); }));
    }
}

void AppRuntime::connectModernEvents(QWidget *w, const QString &name)
{
    if (ChipsWidget *c = qobject_cast<ChipsWidget *>(w)) {
        connect(c, &ChipsWidget::changed, this, [this, name](const QString &v) { dispatch(name, QStringLiteral("changed"), QVariantList() << v); });
        connect(c, &ChipsWidget::chipClicked, this, [this, name](const QString &v) { dispatch(name, QStringLiteral("clicked"), QVariantList() << v); });
        connect(c, &ChipsWidget::chipRemoved, this, [this, name](const QString &v) { dispatch(name, QStringLiteral("removed"), QVariantList() << v); });
        connect(c, &ChipsWidget::chipAdded, this, [this, name](const QString &v) { dispatch(name, QStringLiteral("added"), QVariantList() << v); });
        return;
    }
    if (TabBarWidget *tb = qobject_cast<TabBarWidget *>(w)) {
        connect(tb, &TabBarWidget::changed, this, [this, name](int i, const QString &v) { dispatch(name, QStringLiteral("changed"), QVariantList() << v << i); });
        return;
    }
    if (StepsWidget *st = qobject_cast<StepsWidget *>(w)) {
        connect(st, &StepsWidget::changed, this, [this, name](int i, const QString &v) { dispatch(name, QStringLiteral("changed"), QVariantList() << i << v); });
        return;
    }
    if (AccordionWidget *a = qobject_cast<AccordionWidget *>(w)) {
        connect(a, &AccordionWidget::changed, this, [this, name](int i, const QString &v) { dispatch(name, QStringLiteral("changed"), QVariantList() << i << v); });
        return;
    }
    if (RatingWidget *r = qobject_cast<RatingWidget *>(w)) {
        connect(r, &RatingWidget::changed, this, [this, name](double v) { dispatch(name, QStringLiteral("changed"), QVariantList() << v); });
        return;
    }
    if (ColorPickerWidget *cp = qobject_cast<ColorPickerWidget *>(w)) {
        connect(cp, &ColorPickerWidget::changed, this, [this, name](const QString &v) { dispatch(name, QStringLiteral("changed"), QVariantList() << v); });
        return;
    }
    if (BreadcrumbWidget *b = qobject_cast<BreadcrumbWidget *>(w)) {
        connect(b, &BreadcrumbWidget::itemClicked, this, [this, name](int i, const QString &v) { dispatch(name, QStringLiteral("clicked"), QVariantList() << v << i); });
        return;
    }
    if (AppBarWidget *ab = qobject_cast<AppBarWidget *>(w)) {
        connect(ab, &AppBarWidget::actionClicked, this, [this, name](const QString &v) { dispatch(name, QStringLiteral("action"), QVariantList() << v); });
        connect(ab, &ModernBase::clicked, this, [this, name]() { dispatch(name, QStringLiteral("clicked")); });
        return;
    }
    if (TimelineWidget *tl = qobject_cast<TimelineWidget *>(w)) {
        connect(tl, &TimelineWidget::itemClicked, this, [this, name](int i, const QString &v) { dispatch(name, QStringLiteral("clicked"), QVariantList() << v << i); });
        return;
    }
    if (AlertWidget *al = qobject_cast<AlertWidget *>(w)) {
        connect(al, &AlertWidget::closed, this, [this, name]() { dispatch(name, QStringLiteral("closed")); });
        connect(al, &ModernBase::clicked, this, [this, name]() { dispatch(name, QStringLiteral("clicked")); });
        return;
    }
    if (CardListWidget *cl = qobject_cast<CardListWidget *>(w)) {
        connect(cl, &CardListWidget::rowSelected, this, [this, name, cl](int i, const QString &v) {
            dispatch(name, QStringLiteral("selected"), QVariantList() << v << i << QVariant(cl->rows().value(i)));
        });
        return;
    }
    if (ModernBase *mb = qobject_cast<ModernBase *>(w)) {
        connect(mb, &ModernBase::clicked, this, [this, name]() { dispatch(name, QStringLiteral("clicked")); });
    }
}

void AppRuntime::dispatch(const QString &widget, const QString &event, const QVariantList &args)
{
    if (m_scripts) m_scripts->dispatch(widget, event, args);
}

void AppRuntime::runBuiltinAction(QWidget *w, const WidgetItem &item)
{
    Q_UNUSED(w);
    const QString t = item.type;
    if (t == QLatin1String("Button")) {
        QString action = item.prop("action", QStringLiteral("none")).toString();
        if (action == QLatin1String("refresh")) { if (m_binder) m_binder->refreshAll(); }
        else if (action == QLatin1String("report")) {
            ReportBuilder rb(m_db);
            rb.setTitle(m_project.name + QStringLiteral(" - Data Analysis"));
            rb.fullAnalysis();
            showReport(rb);
        } else if (action == QLatin1String("showForm")) showForm(item.prop("actionArg").toString());
        else if (action == QLatin1String("quit")) quit();
        else if (action == QLatin1String("runMacro")) runMacro(item.prop("actionArg").toString());
        else if (action == QLatin1String("rebuildSheets")) {
            QStringList errors;
            int n = SheetBuilder::rebuildAll(*m_db, &errors);
            foreach (const QString &e, errors) reportError(QStringLiteral("Custom sheet ") + e);
            print(QStringLiteral("Rebuilt %1 custom sheet(s)").arg(n));
            if (m_binder) m_binder->refreshAll();
        }
        else if (action == QLatin1String("exportAll")) {
            QString path = saveFile(QStringLiteral("Excel workbook (*.xlsx)"), m_project.name + QStringLiteral(".xlsx"));
            if (!path.isEmpty()) {
                QString err;
                if (exportExcel(m_db->tables(), QString(), path, &err)) setStatus(QStringLiteral("Exported to %1").arg(path));
                else message(err, QStringLiteral("Export failed"));
            }
        }
    } else if (t == QLatin1String("ExcelImport")) {
        QString path = item.prop("filePath").toString();
        if (path.isEmpty()) path = openFile(QStringLiteral("Excel / CSV (*.xlsx *.xlsm *.csv *.tsv *.txt);;All files (*)"), QStringLiteral("Import Excel"));
        if (path.isEmpty()) return;
        QStringList sheets;
        foreach (const QString &s, item.prop("sheets").toString().split(',')) if (!s.trimmed().isEmpty()) sheets << s.trimmed();
        QString err;
        QStringList tables = importExcel(path, sheets, item.prop("tablePrefix").toString(), item.prop("mode").toString() != QLatin1String("append"), &err);
        if (!err.isEmpty() && tables.isEmpty()) message(err, QStringLiteral("Import failed"));
        else setStatus(QStringLiteral("Imported %1 sheet(s) from %2").arg(tables.size()).arg(QFileInfo(path).fileName()));
        dispatch(item.name, QStringLiteral("clicked"));
        dispatch(item.name, QStringLiteral("imported"), QVariantList() << QVariant(tables));
    } else if (t == QLatin1String("ExcelExport")) {
        QString path = item.prop("filePath").toString();
        if (path.isEmpty()) path = saveFile(QStringLiteral("Excel workbook (*.xlsx);;CSV (*.csv)"), m_project.name + QStringLiteral(".xlsx"));
        if (path.isEmpty()) return;
        QStringList tables;
        foreach (const QString &s, item.prop("sourceTables").toString().split(',')) if (!s.trimmed().isEmpty()) tables << s.trimmed();
        QString sql = item.prop("sourceQuery").toString();
        if (tables.isEmpty() && sql.trimmed().isEmpty()) tables = m_db->tables();
        QString err;
        if (exportExcel(tables, sql, path, &err)) setStatus(QStringLiteral("Exported to %1").arg(path));
        else message(err, QStringLiteral("Export failed"));
        dispatch(item.name, QStringLiteral("clicked"));
        dispatch(item.name, QStringLiteral("exported"), QVariantList() << path);
    } else if (t == QLatin1String("ReportButton")) {
        QStringList tables;
        foreach (const QString &s, item.prop("reportTables").toString().split(',')) if (!s.trimmed().isEmpty()) tables << s.trimmed();
        ReportBuilder rb(m_db);
        rb.setTitle(item.prop("title", QStringLiteral("Data Analysis Report")).toString());
        rb.fullAnalysis(tables, item.prop("includeCharts", true).toBool());
        showReport(rb);
    }
}

QWidget *AppRuntime::form(const QString &name) const
{
    for (int i = 0; i < m_forms.size(); ++i) if (m_forms.at(i).first.compare(name, Qt::CaseInsensitive) == 0) return m_forms.at(i).second.data();
    return 0;
}

QStringList AppRuntime::formNames() const
{
    QStringList n;
    for (int i = 0; i < m_forms.size(); ++i) n << m_forms.at(i).first;
    if (n.isEmpty()) foreach (const FormModel &f, m_project.forms) n << f.name;
    return n;
}

void AppRuntime::showForm(const QString &name)
{
    if (!form(name)) { reportError(QStringLiteral("No form named '%1'").arg(name)); return; }
    m_currentForm = name;
    emit formChanged(name);
}

QWidget *AppRuntime::widget(const QString &name) const
{
    return m_widgets.value(name.toLower()).data();
}

const WidgetItem *AppRuntime::item(const QString &name) const
{
    QHash<QString, WidgetItem>::const_iterator it = m_items.constFind(name.toLower());
    return it == m_items.constEnd() ? 0 : &it.value();
}

QStringList AppRuntime::widgetNames() const
{
    QStringList n;
    foreach (const FormModel &f, m_project.forms) foreach (const WidgetItem &w, f.widgets) n << w.name;
    return n;
}

void AppRuntime::print(const QString &text)
{
    m_log << text;
    emit output(text, false);
    // Output Console widgets show script output too.
    for (QHash<QString, QPointer<QWidget> >::const_iterator it = m_widgets.constBegin(); it != m_widgets.constEnd(); ++it)
        if (it.value() && WidgetFactory::typeOf(it.value()) == QLatin1String("Console"))
            static_cast<QPlainTextEdit *>(it.value().data())->appendPlainText(text);
}

void AppRuntime::reportError(const QString &text)
{
    m_log << QStringLiteral("ERROR: ") + text;
    emit output(text, true);
    for (QHash<QString, QPointer<QWidget> >::const_iterator it = m_widgets.constBegin(); it != m_widgets.constEnd(); ++it)
        if (it.value() && WidgetFactory::typeOf(it.value()) == QLatin1String("Console"))
            static_cast<QPlainTextEdit *>(it.value().data())->appendPlainText(QStringLiteral("ERROR: ") + text);
}

void AppRuntime::message(const QString &text, const QString &title)
{
    m_log << QStringLiteral("[message] ") + text;
    if (m_headless) { if (!m_answers.isEmpty()) m_answers.dequeue(); return; }
    QMessageBox::information(m_dialogParent, title.isEmpty() ? m_project.name : title, text);
}

bool AppRuntime::confirm(const QString &text, const QString &title)
{
    if (m_headless) return m_answers.isEmpty() ? true : m_answers.dequeue().toBool();
    return QMessageBox::question(m_dialogParent, title.isEmpty() ? m_project.name : title, text, QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes;
}

QString AppRuntime::input(const QString &prompt, const QString &def, const QString &title, bool *ok)
{
    if (m_headless) {
        if (ok) *ok = true;
        return m_answers.isEmpty() ? def : m_answers.dequeue().toString();
    }
    bool accepted = false;
    QString r = QInputDialog::getText(m_dialogParent, title.isEmpty() ? m_project.name : title, prompt, QLineEdit::Normal, def, &accepted);
    if (ok) *ok = accepted;
    return r;
}

QString AppRuntime::openFile(const QString &filter, const QString &title)
{
    if (m_headless) return m_answers.isEmpty() ? QString() : m_answers.dequeue().toString();
    return QFileDialog::getOpenFileName(m_dialogParent, title.isEmpty() ? QStringLiteral("Open") : title, QString(), filter);
}

QString AppRuntime::saveFile(const QString &filter, const QString &defaultName)
{
    if (m_headless) return m_answers.isEmpty() ? QString() : m_answers.dequeue().toString();
    return QFileDialog::getSaveFileName(m_dialogParent, QStringLiteral("Save"), defaultName, filter);
}

void AppRuntime::setStatus(const QString &text)
{
    emit statusMessage(text);
}

void AppRuntime::quit()
{
    emit quitRequested();
}

QStringList AppRuntime::importExcel(const QString &path, const QStringList &sheets, const QString &prefix, bool replace, QString *error)
{
    QString err;
    QList<ImportResult> results = Importer::importFile(*m_db, path, sheets, prefix, replace, &err);
    QStringList tables;
    QStringList problems;
    foreach (const ImportResult &r, results) {
        if (r.ok()) {
            tables << r.table;
            print(QStringLiteral("Imported sheet '%1' -> table '%2' (%3 rows, %4 columns)").arg(r.sheet, r.table).arg(r.rows).arg(r.columns.size()));
        } else problems << QStringLiteral("%1: %2").arg(r.sheet, r.error);
    }
    if (!err.isEmpty()) problems << err;
    if (!problems.isEmpty()) {
        reportError(problems.join('\n'));
        if (error) *error = problems.join('\n');
    }
    // custom sheets built from the imported tables follow the new data
    if (!tables.isEmpty() && !SheetBuilder::definitions(*m_db).isEmpty()) {
        QStringList sheetErrors;
        int n = SheetBuilder::rebuildAll(*m_db, &sheetErrors);
        if (n > 0) print(QStringLiteral("Rebuilt %1 custom sheet(s)").arg(n));
        foreach (const QString &e, sheetErrors) reportError(QStringLiteral("Custom sheet ") + e);
    }
    if (m_binder) m_binder->refreshAll();
    return tables;
}

bool AppRuntime::exportExcel(const QStringList &tables, const QString &sql, const QString &path, QString *error)
{
    WorkbookData wb;
    foreach (const QString &t, tables) {
        if (!m_db->hasTable(t)) { if (error) *error = QStringLiteral("No such table: %1").arg(t); return false; }
        wb.sheets << Importer::tableToSheet(*m_db, t);
    }
    if (!sql.trimmed().isEmpty()) {
        QString err;
        wb.sheets << Importer::queryToSheet(*m_db, sql, QStringLiteral("Query"), &err);
        if (!err.isEmpty()) { if (error) *error = err; return false; }
    }
    if (QFileInfo(path).suffix().compare(QLatin1String("csv"), Qt::CaseInsensitive) == 0) {
        if (wb.sheets.isEmpty()) return false;
        return Importer::exportTables(*m_db, tables.mid(0, 1), path, error);
    }
    bool ok = Xlsx::write(path, wb, true, error);
    if (ok) print(QStringLiteral("Exported %1 sheet(s) to %2").arg(wb.sheets.size()).arg(path));
    return ok;
}

void AppRuntime::showReport(const ReportBuilder &report)
{
    m_lastReportHtml = report.toHtml(true);
    emit reportShown(m_lastReportHtml);
    if (m_headless) return;
    ReportWindow *w = new ReportWindow(report, m_dialogParent);
    w->show();
}

// ================================================================ RuntimeWindow
RuntimeWindow::RuntimeWindow(AppRuntime *runtime, QWidget *parent) : QMainWindow(parent), m_runtime(runtime)
{
    runtime->setParent(this);
    runtime->setDialogParent(this);
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(runtime->project().name);

    QWidget *central = new QWidget(this);
    QVBoxLayout *l = new QVBoxLayout(central);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    m_tabs = new QTabBar(central);
    m_tabs->setDocumentMode(true);
    m_stack = new QStackedWidget(central);
    int maxW = 400, maxH = 300;
    foreach (const QString &name, runtime->formNames()) {
        QWidget *f = runtime->form(name);
        if (!f) continue;
        QScrollArea *sa = new QScrollArea(m_stack);
        sa->setWidget(f);
        sa->setWidgetResizable(false);
        sa->setFrameShape(QFrame::NoFrame);
        sa->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        m_stack->addWidget(sa);
        m_tabs->addTab(f->windowTitle().isEmpty() ? name : f->windowTitle());
        maxW = qMax(maxW, f->width());
        maxH = qMax(maxH, f->height());
    }
    m_tabs->setVisible(runtime->project().showFormTabs && m_stack->count() > 1);
    l->addWidget(m_tabs);
    l->addWidget(m_stack, 1);
    setCentralWidget(central);
    connect(m_tabs, &QTabBar::currentChanged, this, [this](int i) {
        QStringList names = m_runtime->formNames();
        if (i >= 0 && i < names.size() && m_runtime->currentForm() != names.at(i)) m_runtime->showForm(names.at(i));
    });

    m_console = new QPlainTextEdit(this);
    m_console->setReadOnly(true);
    m_console->setMaximumBlockCount(5000);
    m_consoleDock = new QDockWidget(QStringLiteral("Output"), this);
    m_consoleDock->setObjectName(QStringLiteral("outputDock"));
    m_consoleDock->setWidget(m_console);
    addDockWidget(Qt::BottomDockWidgetArea, m_consoleDock);
    m_consoleDock->setVisible(runtime->project().showConsole);

    QMenu *appMenu = menuBar()->addMenu(QStringLiteral("&App"));
    appMenu->addAction(QStringLiteral("Import Excel / CSV..."), this, SLOT(importExcel()));
    appMenu->addAction(QStringLiteral("Export all data to Excel..."), this, SLOT(exportAll()));
    appMenu->addSeparator();
    appMenu->addAction(QStringLiteral("Data analysis report..."), this, SLOT(analysisReport()));
    appMenu->addSeparator();
    appMenu->addAction(QStringLiteral("E&xit"), this, SLOT(close()));
    QMenu *view = menuBar()->addMenu(QStringLiteral("&View"));
    view->addAction(m_consoleDock->toggleViewAction());
    if (runtime->project().aiAssistant && !runtime->project().hasWidget(QStringLiteral("AiAssistant"))) {
        // Offline AI data assistant: a dock on the right (apps that place an AI Assistant widget on a form use that instead), opened from the menu bar (Ctrl+Shift+A).
        m_aiDock = new QDockWidget(QStringLiteral("AI Assistant"), this);
        m_aiDock->setObjectName(QStringLiteral("aiDock"));
        m_aiDock->setVisible(false);
        addDockWidget(Qt::RightDockWidgetArea, m_aiDock);
        QAction *aiAct = m_aiDock->toggleViewAction();
        aiAct->setText(QStringLiteral("&AI Assistant"));
        aiAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+A")));
        connect(aiAct, &QAction::toggled, this, [this](bool on) {
            if (on && !m_aiDock->widget()) {
                AiPanel *p = new AiPanel(m_runtime->database(), m_aiDock);
                p->setMinimumWidth(420);
                m_aiDock->setWidget(p);
                resizeDocks(QList<QDockWidget *>() << m_aiDock, QList<int>() << qMax(480, width() * 2 / 5), Qt::Horizontal);
            }
        });
        menuBar()->addAction(aiAct);
    }
    QMenu *help = menuBar()->addMenu(QStringLiteral("&Help"));
    help->addAction(QStringLiteral("About"), this, SLOT(about()));

    connect(runtime, SIGNAL(output(QString,bool)), this, SLOT(onOutput(QString,bool)));
    connect(runtime, SIGNAL(formChanged(QString)), this, SLOT(onFormChanged(QString)));
    connect(runtime, SIGNAL(statusMessage(QString)), statusBar(), SLOT(showMessage(QString)));
    connect(runtime, SIGNAL(quitRequested()), this, SLOT(close()));
    foreach (const QString &line, runtime->outputLog()) m_console->appendPlainText(line);
    onFormChanged(runtime->currentForm());
    resize(qMin(maxW + 40, 1600), qMin(maxH + 90 + (m_consoleDock->isVisible() ? 150 : 0), 1000));
    statusBar()->showMessage(QStringLiteral("Ready"));
}

void RuntimeWindow::closeEvent(QCloseEvent *e)
{
    m_runtime->stop();
    QMainWindow::closeEvent(e);
}

void RuntimeWindow::onOutput(const QString &text, bool isError)
{
    if (isError) {
        m_console->appendHtml(QStringLiteral("<span style='color:%1'>%2</span>").arg(Theme::hex(QStringLiteral("danger")), text.toHtmlEscaped().replace('\n', QStringLiteral("<br>"))));
        if (!m_consoleDock->isVisible()) m_consoleDock->show();
        statusBar()->showMessage(QStringLiteral("Error: ") + text.section('\n', 0, 0), 8000);
    } else {
        m_console->appendPlainText(text);
    }
}

void RuntimeWindow::onFormChanged(const QString &name)
{
    QStringList names = m_runtime->formNames();
    int i = names.indexOf(name);
    if (i < 0) return;
    m_stack->setCurrentIndex(i);
    if (m_tabs->currentIndex() != i) m_tabs->setCurrentIndex(i);
    QWidget *f = m_runtime->form(name);
    if (f) setWindowTitle(m_runtime->project().name + (names.size() > 1 ? QStringLiteral(" - ") + f->windowTitle() : QString()));
}

void RuntimeWindow::importExcel()
{
    QString path = m_runtime->openFile(QStringLiteral("Excel / CSV (*.xlsx *.xlsm *.csv *.tsv *.txt)"), QStringLiteral("Import Excel"));
    if (path.isEmpty()) return;
    QString err;
    QStringList t = m_runtime->importExcel(path, QStringList(), QString(), true, &err);
    if (t.isEmpty() && !err.isEmpty()) QMessageBox::warning(this, QStringLiteral("Import"), err);
    else statusBar()->showMessage(QStringLiteral("Imported %1 table(s): %2").arg(t.size()).arg(t.join(", ")), 8000);
}

void RuntimeWindow::exportAll()
{
    QString path = m_runtime->saveFile(QStringLiteral("Excel workbook (*.xlsx)"), m_runtime->project().name + QStringLiteral(".xlsx"));
    if (path.isEmpty()) return;
    QString err;
    if (!m_runtime->exportExcel(m_runtime->database()->tables(), QString(), path, &err)) QMessageBox::warning(this, QStringLiteral("Export"), err);
    else statusBar()->showMessage(QStringLiteral("Exported to %1").arg(path), 8000);
}

void RuntimeWindow::analysisReport()
{
    ReportBuilder rb(m_runtime->database());
    rb.setTitle(m_runtime->project().name + QStringLiteral(" - Data Analysis"));
    rb.fullAnalysis();
    m_runtime->showReport(rb);
}

void RuntimeWindow::about()
{
    QMessageBox::about(this, m_runtime->project().name,
                       QStringLiteral("<b>%1</b> %2<br>%3<br><br>Built with SuperGUIAppBuilder %4 (Qt %5).")
                           .arg(m_runtime->project().name.toHtmlEscaped(), m_runtime->project().version.toHtmlEscaped(),
                                m_runtime->project().author.toHtmlEscaped(), QLatin1String(SGAB_VERSION), QString::fromLatin1(qVersion())));
}

bool AppRuntime::runMacro(const QString &name)
{
    if (!m_scripts) return false;
    QString n = name.trimmed();
    if (n.isEmpty()) { reportError(QStringLiteral("runMacro: no macro name")); return false; }
    if (!m_scripts->hasFunction(n)) { reportError(QStringLiteral("Macro '%1' was not found (a Sub/function without parameters in any module)").arg(n)); return false; }
    if (!m_scripts->callFunction(n)) return false;
    if (m_binder) m_binder->refreshAll();
    return true;
}

AiPanel *RuntimeWindow::aiPanel(bool create)
{
    if (!m_aiDock) return 0;
    if (create) {
        if (!m_aiDock->widget()) {
            AiPanel *p = new AiPanel(m_runtime->database(), m_aiDock);
            p->setMinimumWidth(420);
            m_aiDock->setWidget(p);
        }
        m_aiDock->show();
        resizeDocks(QList<QDockWidget *>() << m_aiDock, QList<int>() << qMax(480, width() * 2 / 5), Qt::Horizontal);
    }
    return qobject_cast<AiPanel *>(m_aiDock->widget());
}
