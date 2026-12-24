#include "theme.h"
#include "runtime.h"
#include "compat.h"
#include "aipanel.h"
#include "navbar.h"
#include "extrawidgets.h"
#include "datagrid.h"
#include "tablemanager.h"
#include "loginwidgets.h"
#include "winhello.h"
#ifndef SGAB_NO_LLM
#include "facedialog.h"
#endif
#include <QSettings>
#include <QTimer>
#include "modernwidgets.h"
#include "qrwidgets.h"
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
#include "scriptapi.h"
#include "scripthost.h"
#include "sheetbuilder.h"
#include "widgetfactory.h"
#include "xlsx.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCalendarWidget>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDialog>
#include <QDesktopWidget>
#include <QKeyEvent>
#include <QPainter>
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
#include <QVector>
#include <QSet>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabBar>
#include <QTableView>
#include <QVBoxLayout>
#include <QtEndian>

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

// Shows a form and tells the runtime how much room it has
class FormArea : public QScrollArea {
public:
    FormArea(AppRuntime *rt, const QString &form, QWidget *parent) : QScrollArea(parent), m_rt(rt), m_form(form)
    {
        setWidget(rt->form(form));
        setWidgetResizable(false);
        setFrameShape(QFrame::NoFrame);
        setAlignment(Qt::AlignLeft | Qt::AlignTop);
    }
protected:
    void resizeEvent(QResizeEvent *e) override
    {
        QScrollArea::resizeEvent(e);
        if (m_rt) m_rt->fitForm(m_form, maximumViewportSize());
    }
private:
    QPointer<AppRuntime> m_rt;
    QString m_form;
};

// Counts running handlers and dialogs, also when the runtime goes away meanwhile
class Busy {
public:
    Busy(AppRuntime *rt, int *counter) : m_rt(rt), m_counter(counter) { ++*m_counter; }
    ~Busy() { if (m_rt) --*m_counter; }
private:
    QPointer<AppRuntime> m_rt;
    int *m_counter;
};
}

// The window of a form that opens as a window or a dialog. It is kept (hidden) between two openings.
class FormWindow : public QDialog {
public:
    FormWindow(AppRuntime *rt, const FormModel &form, QWidget *parent)
        : QDialog(parent), formName(form.name), dialog(false), open(false), asking(false), m_rt(rt), m_form(form), m_placed(false)
    {
        setObjectName(form.name + QStringLiteral("Window"));
        setWindowTitle(form.title.isEmpty() ? form.name : form.title);
        QVBoxLayout *l = new QVBoxLayout(this);
        l->setContentsMargins(0, 0, 0, 0);
        m_area = new FormArea(rt, form.name, this);
        m_area->setFocusPolicy(Qt::NoFocus);
        l->addWidget(m_area);
    }

    const QString formName;
    bool dialog;            // opened with openDialog: the app waits for it
    bool open;
    bool asking;            // a closing handler is running
    QVariant result;

    void prepare(bool asDialog, QWidget *over)
    {
        dialog = asDialog;
        result = QVariant();
        // A dialog stays in front of the window it was opened from. A window is independent: it can go
        // behind the main window and has its own button in the task bar.
        Qt::WindowFlags flags = asDialog ? Qt::Dialog | Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint
                                         : Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::WindowMinimizeButtonHint | Qt::WindowCloseButtonHint;
        if (m_form.resizable && !asDialog) flags |= Qt::WindowMaximizeButtonHint;
        QWidget *owner = asDialog ? over : 0;
        if (owner != parentWidget() || windowFlags() != flags) setParent(owner, flags);
        if (over) setWindowIcon(over->windowIcon());
        setWindowModality(asDialog ? Qt::ApplicationModal : Qt::NonModal);
        const QRect screen = QApplication::desktop()->availableGeometry(over ? over : this);
        if (!m_placed) {
            const QSize size = QSize(m_form.width, m_form.height).boundedTo(screen.size() - QSize(40, 60));
            if (m_form.resizable) {
                setMinimumSize(QSize(200, 120).boundedTo(size));
                resize(size);
            } else setFixedSize(size);
        }
        if (!m_placed || asDialog) {
            QPoint at = (over ? over->frameGeometry() : screen).center() - rect().center();
            if (!asDialog) at += QPoint(28, 28) * (1 + m_rt->openForms().size() % 6);
            at.setX(qBound(screen.left() + 8, at.x(), qMax(screen.left() + 8, screen.right() - width() - 8)));
            at.setY(qBound(screen.top() + 30, at.y(), qMax(screen.top() + 30, screen.bottom() - height() - 8)));
            move(at);
        }
        m_placed = true;
    }

    void focusFirstField()
    {
        QWidget *form = m_area->widget();
        if (!form || (focusWidget() && focusWidget()->isVisibleTo(this) && form->isAncestorOf(focusWidget()))) return;
        for (QWidget *w = form->nextInFocusChain(); w && w != form; w = w->nextInFocusChain())
            if (form->isAncestorOf(w) && (w->focusPolicy() & Qt::TabFocus) && w->isEnabled() && w->isVisibleTo(this) && !qobject_cast<QAbstractButton *>(w)) {
                w->setFocus(Qt::TabFocusReason);
                return;
            }
    }

    void finish(const QVariant &value)
    {
        result = value;
        open = false;
        QDialog::done(QDialog::Accepted);       // hides the window and ends exec()
    }

    void reject() override { if (m_rt) m_rt->askToClose(this); }

protected:
    void closeEvent(QCloseEvent *e) override
    {
        if (!open) { e->accept(); return; }
        e->ignore();
        if (m_rt) m_rt->askToClose(this);
    }

    void keyPressEvent(QKeyEvent *e) override
    {
        const bool enter = e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter;
        if ((enter && !(e->modifiers() & ~Qt::KeypadModifier)) || e->key() == Qt::Key_Escape) {
            QAbstractButton *b = m_rt ? qobject_cast<QAbstractButton *>(m_rt->widget(enter ? m_form.acceptButton : m_form.cancelButton)) : 0;
            if (b && b->window() == this) { if (b->isEnabled() && !b->isHidden()) b->click(); }
            else if (!enter && dialog) reject();
            e->accept();
            return;
        }
        QWidget::keyPressEvent(e);
    }

    bool event(QEvent *e) override
    {
        if (e->type() == QEvent::WindowActivate && m_rt && open && !dialog) m_rt->m_lastEventForm = formName;
        return QDialog::event(e);
    }

private:
    QPointer<AppRuntime> m_rt;
    FormModel m_form;
    FormArea *m_area;
    bool m_placed;
};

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
    prepareLogin();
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

    m_currentForm = m_project.firstPage();
    if (isLocked() || !canOpenForm(m_currentForm)) m_currentForm = homeForm();
    m_started = true;
    updateSecurityWidgets();
    if (runScripts) {
        dispatch(QStringLiteral("app"), QStringLiteral("start"));
        foreach (const FormModel &f, m_project.forms) dispatch(f.name, QStringLiteral("load"));
        if (m_history.isEmpty() && form(m_currentForm) && !isLocked()) showForm(m_currentForm);      // unless a handler has turned to a page already
    }
    return true;
}

void AppRuntime::stop()
{
    if (!m_started) return;
    m_started = false;
    foreach (const QPointer<FormWindow> &w, m_windows) if (w && w->open) w->finish(QVariant());
    m_openForms.clear();
    if (m_scripts) { delete m_scripts; m_scripts = 0; }
    if (m_binder) { m_binder->unbindAll(); delete m_binder; m_binder = 0; }
    for (int i = 0; i < m_forms.size(); ++i) if (m_forms[i].second) delete m_forms[i].second.data();
    m_forms.clear();
    foreach (const QPointer<FormWindow> &w, m_windows) if (w) { w->hide(); w->deleteLater(); }
    m_windows.clear();
    m_widgets.clear();
    m_user = Auth::User();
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

void AppRuntime::fitForm(const QString &name, const QSize &available)
{
    m_formRoom.insert(name.toLower(), available);
    placeForm(name);
}

void AppRuntime::placeForm(const QString &name)
{
    QWidget *f = form(name);
    const FormModel *model = 0;
    foreach (const FormModel &fm, m_project.forms) if (fm.name.compare(name, Qt::CaseInsensitive) == 0) model = &fm;
    const QSize room = m_formRoom.value(name.toLower());
    if (!f || !model || !room.isValid() || !m_project.stretchForms) return;
    const QSize base(qMax(1, model->width), qMax(1, model->height));
    const QSize size = base.expandedTo(room);

    // Types that show more when they get more height, containers that may follow, and types that keep their size.
    static const QSet<QString> tall = QSet<QString>() << "DataGrid" << "Spreadsheet" << "PivotTable" << "TreeView" << "Chart" << "TextEdit" << "ListBox"
        << "CardList" << "Timeline" << "ReportView" << "Console" << "AiAssistant" << "UserManager" << "Accordion" << "QrScanner";
    static const QSet<QString> container = QSet<QString>() << "Card" << "Panel" << "GroupBox";
    static const QSet<QString> fixedWidth = QSet<QString>() << "Icon" << "Avatar" << "ToggleSwitch" << "CheckBox" << "RadioButton" << "Spinner" << "ColorPicker" << "QrCode";

    QList<QPair<QWidget *, WidgetItem> > items;
    bool stretch = false;
    for (QHash<QString, WidgetItem>::const_iterator it = m_items.constBegin(); it != m_items.constEnd(); ++it) {
        QWidget *w = m_widgets.value(it.key());
        if (!w || w->parentWidget() != f) continue;
        items << qMakePair(w, it.value());
        if (tall.contains(it.value().type) || it.value().type == QLatin1String("AppBar")) stretch = true;
    }
    f->resize(size);
    if (!stretch) {
        const QPoint by((size.width() - base.width()) / 2, (size.height() - base.height()) / 2);
        for (int i = 0; i < items.size(); ++i) items[i].first->setGeometry(items[i].second.geometry.translated(by));
        return;
    }

    // Extra height goes to the horizontal bands that only hold tables, charts, lists and containers, so
    // buttons and input fields keep their height and nothing starts to overlap.
    const int extra = size.height() - base.height();
    QVector<char> band;   // 1 = can grow, 2 = has something that cannot
    int growing = 0;
    // First choice: at least 40 pixels (less is mostly the gap between two rows of fields), and the space
    // between a card's title and its first field stays as designed. Tight forms: settle for less.
    for (int pass = 0; pass < 3 && !growing; ++pass) {
        const int least = pass == 1 ? 16 : 40;
        band = QVector<char>(base.height(), 0);
        for (int i = 0; i < items.size(); ++i) {
            const WidgetItem &it = items[i].second;
            int from = it.geometry.top(), to = it.geometry.bottom();
            char mark = tall.contains(it.type) ? 1 : 2;
            if (container.contains(it.type)) {
                if (pass == 2) continue;
                int first = to + 1;
                for (int k = 0; k < items.size(); ++k)
                    if (k != i && it.geometry.contains(items[k].second.geometry)) first = qMin(first, items[k].second.geometry.top());
                if (first > to) continue;
                to = first - 1;
                mark = 2;
            }
            for (int y = qMax(0, from); y <= qMin(base.height() - 1, to); ++y) band[y] = qMax(band[y], mark);
        }
        for (int y = 0; y < band.size();) {
            int end = y;
            while (end < band.size() && band[end] == band[y]) ++end;
            const bool grows = band[y] == 1 && end - y >= least;
            if (band[y] == 1 && !grows) for (int k = y; k < end; ++k) band[k] = 0;
            if (grows) growing += end - y;
            y = end;
        }
    }
    QVector<int> top(base.height() + 1, 0);   // designed y -> y in the window
    int grown = 0;
    for (int y = 0; y < base.height(); ++y) {
        top[y] = y + (growing ? int(qint64(extra) * grown / growing) : 0);
        if (band[y] == 1) ++grown;
    }
    top[base.height()] = base.height() + (growing ? extra : 0);
    const double sx = double(size.width()) / base.width();
    for (int i = 0; i < items.size(); ++i) {
        const WidgetItem &it = items[i].second;
        const QRect g = it.geometry;
        const int x1 = qRound(g.left() * sx), x2 = fixedWidth.contains(it.type) ? x1 + g.width() : qRound((g.left() + g.width()) * sx);
        const int t = g.top(), b = g.top() + g.height();
        const int y1 = t < 0 ? t : t > base.height() ? t + top[base.height()] - base.height() : top[t];
        const int y2 = b < 0 ? b : b > base.height() ? b + top[base.height()] - base.height() : top[b];
        items[i].first->setGeometry(x1, y1, qMax(1, x2 - x1), qMax(1, y2 - y1));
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
    placeForm(form);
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

// The property that holds what the user enters in a widget
static QString contentProperty(const QString &type)
{
    static const QHash<QString, QString> keys = []() {
        QHash<QString, QString> h;
        foreach (const char *t, QList<const char *>() << "LineEdit" << "TextEdit" << "FilePicker" << "QrCode") h.insert(QLatin1String(t), QStringLiteral("text"));
        foreach (const char *t, QList<const char *>() << "SpinBox" << "DoubleSpinBox" << "Slider" << "Dial" << "ProgressBar" << "Rating" << "ColorPicker"
                                                      << "TimeEdit" << "DateTimeEdit" << "ProgressRing" << "Gauge" << "LcdNumber")
            h.insert(QLatin1String(t), QStringLiteral("value"));
        foreach (const char *t, QList<const char *>() << "CheckBox" << "RadioButton" << "ToggleSwitch") h.insert(QLatin1String(t), QStringLiteral("checked"));
        foreach (const char *t, QList<const char *>() << "TabBar" << "Steps") h.insert(QLatin1String(t), QStringLiteral("current"));
        h.insert(QStringLiteral("Accordion"), QStringLiteral("open"));
        h.insert(QStringLiteral("Tags"), QStringLiteral("selected"));
        h.insert(QStringLiteral("DateEdit"), QStringLiteral("date"));
        h.insert(QStringLiteral("ComboBox"), QStringLiteral("items"));
        h.insert(QStringLiteral("ListBox"), QStringLiteral("items"));
        return h;
    }();
    return keys.value(type);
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
    if (m_binder) m_binder->updateItem(w, item);
    if (l == QLatin1String("x") || l == QLatin1String("y") || l == QLatin1String("w") || l == QLatin1String("h") ||
        l == QLatin1String("width") || l == QLatin1String("height")) {
        w->setGeometry(item.geometry);
        if (w->parentWidget()) placeForm(w->parentWidget()->objectName());
        return true;
    }
    const bool visible = w->isVisible() || !w->isHidden();
    // What the user typed or picked stays when code changes the look of a widget (a red border, another font...).
    const QString contentKey = contentProperty(item.type);
    const bool keepContent = !contentKey.isEmpty() && key != contentKey;
    const bool isList = item.type == QLatin1String("ComboBox") || item.type == QLatin1String("ListBox");
    const QVariant content = isList ? WidgetAdapter::value(w) : QVariant();
    const bool blocked = w->signalsBlocked();
    if (keepContent) {
        if (isList) {
            if (key != QLatin1String("addAllItem") && key != QLatin1String("itemsQuery") && key != QLatin1String("itemsTable") && key != QLatin1String("itemsColumn")) {
                QVariantList items = WidgetAdapter::items(w);
                if (item.prop("addAllItem", false).toBool() && !items.isEmpty()) items.removeFirst();
                item.props.insert(contentKey, items);
            }
        } else if (contentKey == QLatin1String("current") || contentKey == QLatin1String("open")) {
            item.props.insert(contentKey, WidgetAdapter::currentIndex(w));
        } else if (contentKey == QLatin1String("selected")) {
            if (item.prop("selectable", QStringLiteral("none")).toString() != QLatin1String("none"))
                item.props.insert(contentKey, WidgetAdapter::value(w).toString().split(QStringLiteral(", "), SGAB_SKIP_EMPTY));
        } else {
            item.props.insert(contentKey, qobject_cast<QAbstractButton *>(w) ? QVariant(static_cast<QAbstractButton *>(w)->isChecked()) : WidgetAdapter::value(w));
        }
        w->blockSignals(true);
    }
    const QRect shown = w->geometry();              // as stretched to the window
    WidgetFactory::applyProperties(w, item, false);
    w->setGeometry(shown);
    if (!visible && !(wt && wt->prop(key) && key == QLatin1String("visible"))) w->setVisible(false);
    if (key.startsWith(QLatin1String("bind")) || key == QLatin1String("filter") || key == QLatin1String("labelColumn") ||
        key == QLatin1String("valueColumn") || key == QLatin1String("aggregate") || key == QLatin1String("targetGrid") ||
        key == QLatin1String("filePath") || key == QLatin1String("sheet") || key == QLatin1String("rowField") ||
        key == QLatin1String("columnField") || key == QLatin1String("valueField") || key == QLatin1String("groupColumns")) {
        if (m_binder) { m_binder->unbind(w); m_binder->bind(w, item); }
    } else if (m_binder) {
        m_binder->refreshWidget(w);
    }
    if (keepContent && isList && WidgetAdapter::items(w).contains(content.toString())) WidgetAdapter::setValue(w, content);
    w->blockSignals(blocked);
    return true;
}

void AppRuntime::rememberProperty(const QString &name, const QString &key, const QVariant &value)
{
    const QString lname = name.toLower();
    if (!m_items.contains(lname)) return;
    WidgetItem &item = m_items[lname];
    const WidgetType *wt = WidgetRegistry::instance().type(item.type);
    if (!wt) return;
    if (wt->prop(key)) { item.props.insert(key, value); if (m_binder) m_binder->updateItem(m_widgets.value(lname), item); return; }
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
    const QString l = key.toLower();
    const QRect g = item.geometry;   // as designed or set by code, not as stretched to the window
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
    if (LoginPanel *lp = qobject_cast<LoginPanel *>(w)) {
        const bool remember = item.prop("rememberUser", true).toBool();
        connect(lp, &LoginPanel::signInRequested, this, [this, lp, name, remember](const QString &user, const QString &password) {
            QString err;
            lp->setBusy(true);
            const bool ok = login(user, password, &err);
            lp->setBusy(false);
            lp->clearPassword();
            if (ok) {
                lp->clearMessage();
                if (remember) QSettings().setValue(QStringLiteral("sgab/lastUser/") + m_project.name, m_user.name);
                dispatch(name, QStringLiteral("login"), QVariantList() << m_user.name << m_user.role);
            } else {
                lp->showError(err);
                lp->focusFirstEmpty();
                dispatch(name, QStringLiteral("failed"), QVariantList() << user << err);
            }
        });
        connect(lp, &LoginPanel::createRequested, this, [this, lp, name, remember](const QString &user, const QString &password, const QString &confirm, const QString &full) {
            QString err;
            lp->setBusy(true);
            const bool ok = createAccount(user, password, confirm, full, &err);
            lp->setBusy(false);
            lp->clearPassword();
            if (ok) {
                const bool keys = lp->setUpKeysNext();
                lp->setMode(LoginPanel::SignIn);
                if (keys && !m_headless) QTimer::singleShot(0, this, [this]() { promptSignInKeys(true); });
                if (remember) QSettings().setValue(QStringLiteral("sgab/lastUser/") + m_project.name, m_user.name);
                dispatch(name, QStringLiteral("login"), QVariantList() << m_user.name << m_user.role);
            } else {
                lp->showError(err);
            }
        });
        auto withKey = [this, lp, name, remember](Auth::KeyKind kind) {
            QString err;
            if (loginWithKey(kind, &err)) {
                if (remember) QSettings().setValue(QStringLiteral("sgab/lastUser/") + m_project.name, m_user.name);
                dispatch(name, QStringLiteral("login"), QVariantList() << m_user.name << m_user.role);
            } else if (!err.isEmpty()) {
                lp->showError(err);
                dispatch(name, QStringLiteral("failed"), QVariantList() << QString() << err);
            }
        };
        connect(lp, &LoginPanel::faceRequested, this, [withKey]() { withKey(Auth::FaceKey); });
        connect(lp, &LoginPanel::fingerprintRequested, this, [withKey]() { withKey(Auth::FingerprintKey); });
        if (remember) lp->setUserName(QSettings().value(QStringLiteral("sgab/lastUser/") + m_project.name).toString());
        return;
    }
    if (DataGridView *g = qobject_cast<DataGridView *>(w)) {
        connect(g, &DataGridView::cellEdited, this, [this, name](int row, const QString &column, const QVariant &value, const QVariant &before) {
            dispatch(name, QStringLiteral("cellEdited"), QVariantList() << row + 1 << column << value << before);
        });
        connect(g, &DataGridView::rowAdded, this, [this, name](const QVariant &id) { dispatch(name, QStringLiteral("rowAdded"), QVariantList() << id); });
        connect(g, &DataGridView::rowsDeleted, this, [this, name](int n) { dispatch(name, QStringLiteral("rowsDeleted"), QVariantList() << n); });
        connect(g, &DataGridView::filterChanged, this, [this, name, g]() { dispatch(name, QStringLiteral("filtered"), QVariantList() << (g->model() ? g->model()->rowCount() : 0)); });
        connect(g, &DataGridView::doubleClicked, this, [this, name, g](const QModelIndex &i) {
            dispatch(name, QStringLiteral("doubleClicked"), QVariantList() << m_binder->gridRow(g, i.row()) << g->columnNames().value(i.column()));
        });
        return;
    }
    if (TableManagerWidget *tm = qobject_cast<TableManagerWidget *>(w)) {
        connect(tm, &TableManagerWidget::tableSelected, this, [this, name](const QString &t) { dispatch(name, QStringLiteral("selected"), QVariantList() << t); });
        connect(tm, &TableManagerWidget::tablesChanged, this, [this, name, tm]() { dispatch(name, QStringLiteral("changed"), QVariantList() << tm->currentTable()); });
        connect(tm, &TableManagerWidget::importRequested, this, [this, name, tm]() {
            const QString path = openFile(QStringLiteral("Excel and CSV files (*.xlsx *.xlsm *.csv *.tsv *.txt)"), QStringLiteral("Import into the app"));
            if (path.isEmpty()) return;
            // never replace a table the app already has: files with the same sheet names get a prefix
            QString err, prefix;
            WorkbookData wb;
            if (!Importer::readAny(path, wb, &err)) { message(err, QStringLiteral("Import")); return; }
            foreach (const SheetData &s, wb.sheets) if (m_db->hasTable(Importer::sanitizeName(s.name))) prefix = Importer::sanitizeName(QFileInfo(path).completeBaseName()) + '_';
            for (int k = 2; !prefix.isEmpty(); ++k) {
                bool taken = false;
                foreach (const SheetData &s, wb.sheets) if (m_db->hasTable(prefix + Importer::sanitizeName(s.name))) taken = true;
                if (!taken) break;
                prefix = Importer::sanitizeName(QFileInfo(path).completeBaseName()) + QStringLiteral("_%1_").arg(k);
            }
            const QStringList t = importExcel(path, QStringList(), prefix, true, &err);
            if (t.isEmpty()) { message(err, QStringLiteral("Import")); return; }
            tm->refresh();
            tm->setCurrentTable(t.first());
            dispatch(name, QStringLiteral("changed"), QVariantList() << t.first());
        });
        return;
    }
    if (UserManagerWidget *um = qobject_cast<UserManagerWidget *>(w)) {
        um->setContext(m_db, [this]() { return m_user; }, m_project.minPasswordLength);
        connect(um, &UserManagerWidget::changed, this, [this, name]() { dispatch(name, QStringLiteral("changed")); });
        return;
    }
    if (UserMenuWidget *mu = qobject_cast<UserMenuWidget *>(w)) {
        connect(mu, &UserMenuWidget::signOutRequested, this, [this, name]() { logout(); dispatch(name, QStringLiteral("signedOut")); });
        connect(mu, &UserMenuWidget::changePasswordRequested, this, [this]() { promptChangePassword(false); });
        connect(mu, &UserMenuWidget::keysRequested, this, [this]() { promptSignInKeys(); });
        return;
    }
    if (QPushButton *b = qobject_cast<QPushButton *>(w)) {
        connect(b, &QPushButton::clicked, this, [this, w, item]() {
            if (item.type == QLatin1String("Button") && widgetProperty(item.name, QStringLiteral("action")).toString() == QLatin1String("closeForm")) {
                closeByButton(w, item.name);
                return;
            }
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
    if (QrScannerWidget *qs = qobject_cast<QrScannerWidget *>(w)) {
        connect(qs, &QrScannerWidget::scanned, this, [this, name](const QString &text) {
            const QString target = widgetProperty(name, QStringLiteral("target")).toString().trimmed();
            if (!target.isEmpty() && target.compare(name, Qt::CaseInsensitive) != 0) {
                QWidget *to = widget(target);
                if (!to) reportError(QStringLiteral("%1: there is no widget named '%2' (property target)").arg(name, target));
                else if (DataGridView *g = qobject_cast<DataGridView *>(to)) {
                    if (!g->find(text)) setStatus(QStringLiteral("Not in the table: %1").arg(text));
                } else if (WidgetProxy *p = m_scripts ? m_scripts->proxy(target) : 0) {
                    p->setValue(text);
                } else WidgetAdapter::setValue(to, text);
            }
            dispatch(name, QStringLiteral("scanned"), QVariantList() << text);
        });
        connect(qs, &QrScannerWidget::failed, this, [this, name](const QString &why) { dispatch(name, QStringLiteral("failed"), QVariantList() << why); });
        return;
    }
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
    if (!m_scripts || !m_scripts->hasHandler(widget, event)) return;
    const QPointer<AppRuntime> self(this);
    const Busy busy(this, &m_busy);
    const QString form = formOfWidget(widget);
    m_eventForms << form;
    if (!form.isEmpty()) m_lastEventForm = form;
    m_scripts->dispatch(widget, event, args);
    if (self) m_eventForms.removeLast();
}

QString AppRuntime::formOfWidget(const QString &widget) const
{
    if (QWidget *f = form(widget)) return f->objectName();
    const QWidget *w = this->widget(widget);
    while (w) {
        for (int i = 0; i < m_forms.size(); ++i) if (m_forms.at(i).second.data() == w) return m_forms.at(i).first;
        w = w->parentWidget();
    }
    return QString();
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
        else if (action == QLatin1String("back")) go(-1);
        else if (action == QLatin1String("forward")) go(1);
        else if (action == QLatin1String("quit")) quit();
        else if (action == QLatin1String("signOut")) logout();
        else if (action == QLatin1String("changePassword")) promptChangePassword(false);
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

void AppRuntime::showForm(const QString &nameIn, const QVariant &data)
{
    QWidget *f = form(nameIn);
    if (!f) { reportError(QStringLiteral("No form named '%1'").arg(nameIn)); return; }
    const QString name = f->objectName();
    if (!isPage(name)) {
        const FormModel *fm = m_project.form(name);
        if (fm && fm->opensAs == QLatin1String("dialog")) openDialog(name, data);
        else openWindow(name, data);
        return;
    }
    QString why;
    if (!canOpenForm(name, &why)) {
        setStatus(why);
        print(why);
        if (!isSignedIn() && !m_loginForm.isEmpty() && m_currentForm != m_loginForm) {
            m_currentForm = m_loginForm;
            emit formChanged(m_loginForm);
        }
        return;
    }
    if (name != m_loginForm) {
        Visit v;
        v.form = name;
        v.data = data;
        if (m_historyAt >= 0 && m_history.at(m_historyAt).form == name) m_history[m_historyAt] = v;      // the page again: no new step
        else {
            while (m_history.size() > m_historyAt + 1) m_history.removeLast();
            m_history << v;
            if (m_history.size() > 100) m_history.removeFirst();
            m_historyAt = m_history.size() - 1;
        }
    }
    m_currentForm = name;
    emit formChanged(name);
    emit historyChanged();
    dispatch(name, QStringLiteral("opened"), QVariantList() << data);
}

int AppRuntime::historyIndex(int steps) const
{
    // steps over pages that the person who is signed in now may not open
    int at = m_historyAt;
    const int by = steps < 0 ? -1 : 1;
    for (int left = qAbs(steps); left > 0;) {
        at += by;
        if (at < 0 || at >= m_history.size()) return -1;
        if (canOpenForm(m_history.at(at).form)) --left;
    }
    return at;
}

QString AppRuntime::historyTitle(int steps) const
{
    const int i = historyIndex(steps);
    return i < 0 ? QString() : formTitle(m_history.at(i).form);
}

bool AppRuntime::go(int steps)
{
    const int i = historyIndex(steps);
    if (i < 0 || steps == 0) return false;
    m_historyAt = i;
    const Visit v = m_history.at(i);
    m_currentForm = v.form;
    emit formChanged(v.form);
    emit historyChanged();
    dispatch(v.form, QStringLiteral("opened"), QVariantList() << v.data);
    return true;
}

// ================================================================ windows and dialogs
QWidget *AppRuntime::dialogParent() const
{
    // the top dialog: everything else is blocked by it
    for (int i = m_openForms.size() - 1; i >= 0; --i) {
        FormWindow *w = windowOf(m_openForms.at(i));
        if (w && w->dialog && w->isVisible()) return w;
    }
    FormWindow *active = windowOf(m_eventForms.isEmpty() ? QString() : m_eventForms.last());
    if (active && active->isVisible()) return active;
    foreach (const QString &n, m_openForms) {
        FormWindow *w = windowOf(n);
        if (w && w->isActiveWindow()) return w;
    }
    return m_dialogParent.data();
}

FormWindow *AppRuntime::windowOf(const QString &name) const
{
    return m_windows.value(name.toLower()).data();
}

QWidget *AppRuntime::formWindow(const QString &name) const
{
    return isFormOpen(name) ? windowOf(name) : 0;
}

bool AppRuntime::isFormOpen(const QString &name) const
{
    return m_openForms.contains(name, Qt::CaseInsensitive);
}

QStringList AppRuntime::openForms() const { return m_openForms; }

bool AppRuntime::isBusy() const
{
    return m_busy > 0 || (m_scripts && m_scripts->isPythonCalling());
}

// The window of a form that may be opened now; 0 after saying why not.
FormWindow *AppRuntime::prepareWindow(const QString &nameIn, const char *what)
{
    QWidget *f = form(nameIn);
    if (!f) { reportError(QStringLiteral("%1: no form named '%2'").arg(QLatin1String(what), nameIn)); return 0; }
    const QString name = f->objectName();
    if (isPage(name)) {
        reportError(QStringLiteral("%1: '%2' is a page of the main window. Set its property opensAs to dialog or window (designer, click the empty form), or use app.showForm.")
                        .arg(QLatin1String(what), name));
        return 0;
    }
    QString why;
    if (!canOpenForm(name, &why)) { setStatus(why); print(why); return 0; }
    FormWindow *w = windowOf(name);
    if (!w) {
        w = new FormWindow(this, *m_project.form(name), 0);
        m_windows.insert(name.toLower(), w);
    }
    return w;
}

QVariant AppRuntime::openDialog(const QString &name, const QVariant &data)
{
    if (m_quitting) return QVariant();
    FormWindow *w = prepareWindow(name, "openDialog");
    if (!w) return QVariant();
    if (w->open) {
        reportError(QStringLiteral("openDialog: '%1' is already open.").arg(w->formName));
        w->raise();
        w->activateWindow();
        return QVariant();
    }
    const QPointer<AppRuntime> self(this);
    const QPointer<FormWindow> window(w);
    const Busy busy(this, &m_busy);
    const QString form = w->formName;
    w->prepare(true, dialogParent());
    w->open = true;
    m_openForms << form;
    // a Python handler that waits for this call: let Python run the handlers of the dialog meanwhile
    const QPointer<ScriptHost> scripts(m_scripts);
    const bool python = m_scripts && m_scripts->suspendPython();
    dispatch(form, QStringLiteral("opened"), QVariantList() << data);
    if (self && window && window->open) {          // the opened handler may have closed it again
        if (m_headless) {
            if (m_scripts) m_scripts->waitForPython();
            if (window->open) finishWindow(window, m_answers.isEmpty() ? QVariant() : m_answers.dequeue());
        } else {
            window->focusFirstField();
            window->exec();
        }
    }
    if (python && scripts) scripts->resumePython();
    if (!self || !window) return QVariant();
    m_openForms.removeAll(form);
    const QVariant result = window->result;
    dispatch(form, QStringLiteral("closed"), QVariantList() << result);
    return result;
}

bool AppRuntime::openWindow(const QString &name, const QVariant &data)
{
    if (m_quitting) return false;
    FormWindow *w = prepareWindow(name, "openWindow");
    if (!w) return false;
    if (w->open && w->dialog) { reportError(QStringLiteral("openWindow: '%1' is already open as a dialog.").arg(w->formName)); return false; }
    const QPointer<FormWindow> window(w);
    const QString form = w->formName;
    const bool first = !w->open;
    if (first) {
        w->prepare(false, dialogParent());
        w->open = true;
        m_openForms << form;
    }
    dispatch(form, QStringLiteral("opened"), QVariantList() << data);
    if (!window || !window->open) return false;
    if (m_headless) return true;
    if (first) window->focusFirstField();
    if (window->isMinimized()) window->showNormal();
    else window->show();
    window->raise();
    window->activateWindow();
    return true;
}

void AppRuntime::finishWindow(FormWindow *w, const QVariant &result)
{
    if (!w || !w->open) return;
    const QString form = w->formName;
    const bool dialog = w->dialog;
    w->finish(result);
    if (dialog) return;                            // openDialog() goes on and tells the scripts
    m_openForms.removeAll(form);
    dispatch(form, QStringLiteral("closed"), QVariantList() << result);
}

bool AppRuntime::closeForm(const QVariant &result, const QString &nameIn)
{
    FormWindow *w = 0;
    if (!nameIn.trimmed().isEmpty()) {
        QWidget *f = form(nameIn);
        if (!f) { reportError(QStringLiteral("closeForm: no form named '%1'").arg(nameIn)); return false; }
        if (isPage(f->objectName())) { reportError(QStringLiteral("closeForm: '%1' is a page of the main window and stays there.").arg(f->objectName())); return false; }
        w = windowOf(f->objectName());
        if (!w || !w->open) return false;
    } else {
        for (int i = m_openForms.size() - 1; i >= 0 && !w; --i) {
            FormWindow *d = windowOf(m_openForms.at(i));
            if (d && d->open && d->dialog) w = d;
        }
        const QString from = m_eventForms.isEmpty() ? m_lastEventForm : m_eventForms.last();
        if (!w) w = windowOf(from);
        if (!w || !w->open) { reportError(QStringLiteral("closeForm: no window or dialog is open here.")); return false; }
    }
    finishWindow(w, result);
    return true;
}

// The person wants to close it (Esc, the X, a Cancel button): the closing handler may object with app.keepOpen()
void AppRuntime::askToClose(FormWindow *w)
{
    if (!w || !w->open || w->asking) return;
    const QPointer<AppRuntime> self(this);
    const QPointer<FormWindow> window(w);
    w->asking = true;
    m_keepOpen = false;
    dispatch(w->formName, QStringLiteral("closing"));
    if (self && m_scripts) m_scripts->waitForPython(24 * 3600 * 1000);       // it may ask the person something
    if (!window) return;
    window->asking = false;
    if (!self) return;
    const bool stay = m_keepOpen;
    m_keepOpen = false;
    if (!stay) finishWindow(window, QVariant());
}

// A button with the action closeForm: its click handler runs first and may object with app.keepOpen()
void AppRuntime::closeByButton(QWidget *button, const QString &name)
{
    const QPointer<AppRuntime> self(this);
    m_keepOpen = false;
    dispatch(name, QStringLiteral("clicked"));
    if (self && m_scripts) m_scripts->waitForPython(24 * 3600 * 1000);
    if (!self) return;
    const bool stay = m_keepOpen;
    m_keepOpen = false;
    if (stay || !button) return;
    const QString form = formOfWidget(name);
    if (isPage(form)) { reportError(QStringLiteral("%1: the action closeForm works on forms that open as a dialog or a window.").arg(name)); return; }
    const QString result = widgetProperty(name, QStringLiteral("actionArg")).toString();
    if (result.isEmpty()) askToClose(windowOf(form));
    else finishWindow(windowOf(form), result);
}

bool AppRuntime::closeWindows(bool ask)
{
    const QStringList names = m_openForms;
    for (int i = names.size() - 1; i >= 0; --i) {
        FormWindow *w = windowOf(names.at(i));
        if (!w || !w->open) continue;
        if (ask) {
            const QPointer<AppRuntime> self(this);
            askToClose(w);
            if (!self || isFormOpen(names.at(i))) return false;
        } else finishWindow(w, QVariant());
    }
    return true;
}

bool AppRuntime::setFormTitle(const QString &name, const QString &title)
{
    QWidget *f = form(name);
    if (!f) return false;
    f->setWindowTitle(title);
    FormWindow *w = windowOf(name);
    if (w) w->setWindowTitle(title);
    else if (!isPage(name)) { if (FormModel *fm = m_project.form(f->objectName())) fm->title = title; }
    else emit pageTitleChanged(f->objectName());
    return true;
}

QString AppRuntime::formTitle(const QString &name) const
{
    QWidget *f = form(name);
    return f ? f->windowTitle() : QString();
}

// ================================================================ sign-in
void AppRuntime::prepareLogin()
{
    m_loginForm.clear();
    // the form with a Login Panel (also when sign-in is optional)
    foreach (const FormModel &f, m_project.forms)
        foreach (const WidgetItem &w, f.widgets)
            if (w.type == QLatin1String("LoginPanel") && m_loginForm.isEmpty()) m_loginForm = f.name;
    if (!m_project.loginForm.isEmpty())
        foreach (const FormModel &f, m_project.forms)
            if (f.name.compare(m_project.loginForm, Qt::CaseInsensitive) == 0) m_loginForm = f.name;
    if (!m_project.loginRequired) return;
    Auth::UserStore(m_db).ensure();
    FormModel *lf = 0;
    for (int i = 0; i < m_project.forms.size(); ++i) if (m_project.forms[i].name == m_loginForm) lf = &m_project.forms[i];
    bool hasPanel = false;
    if (lf) foreach (const WidgetItem &w, lf->widgets) if (w.type == QLatin1String("LoginPanel")) hasPanel = true;
    if (lf && hasPanel) return;
    // no login form (or one without a Login Panel): a built-in sign-in screen, centred on a form of the app's size
    FormModel f;
    if (!lf) {
        f.name = m_project.form(QStringLiteral("SignIn")) || m_project.findWidgetByName(QStringLiteral("SignIn"))
                     ? m_project.uniqueFormName(QStringLiteral("SignIn")) : QStringLiteral("SignIn");
        f.title = QStringLiteral("Sign in");
        const FormModel *start = 0;
        for (int i = 0; i < m_project.forms.size(); ++i) if (m_project.forms.at(i).name == m_project.startForm) start = &m_project.forms.at(i);
        if (!start && !m_project.forms.isEmpty()) start = &m_project.forms.first();
        if (start) { f.width = start->width; f.height = start->height; }
        f.background = QStringLiteral("#EEF2F7");
    }
    FormModel &target = lf ? *lf : f;
    WidgetItem panel;
    panel.id = Project::newId();
    panel.type = QStringLiteral("LoginPanel");
    QString pn = QStringLiteral("loginPanel");
    for (int i = 2; m_project.findWidgetByName(pn); ++i) pn = QStringLiteral("loginPanel%1").arg(i);
    panel.name = pn;
    if (const WidgetType *wt = WidgetRegistry::instance().type(panel.type)) panel.props = wt->defaults();
    panel.props[QStringLiteral("title")] = m_project.name;
    const QSize sz(380, 430);
    panel.geometry = QRect(qMax(0, (target.width - sz.width()) / 2), qMax(0, (target.height - sz.height()) / 2), sz.width(), sz.height());
    target.widgets << panel;
    if (!lf) {
        m_project.forms.prepend(f);
        m_loginForm = f.name;
    }
}

int AppRuntime::userCount()
{
    return Auth::UserStore(m_db).count();
}

bool AppRuntime::hasRole(const QString &role) const
{
    if (!m_user.isValid()) return false;
    if (m_user.isAdmin()) return true;
    foreach (const QString &r, role.split(QLatin1Char(',')))
        if (r.trimmed().compare(m_user.role, Qt::CaseInsensitive) == 0) return true;
    return false;
}

bool AppRuntime::canOpenForm(const QString &name, QString *why) const
{
    const FormModel *fm = 0;
    for (int i = 0; i < m_project.forms.size(); ++i)
        if (m_project.forms.at(i).name.compare(name, Qt::CaseInsensitive) == 0) fm = &m_project.forms.at(i);
    if (!fm) { if (why) *why = QStringLiteral("No form named '%1'").arg(name); return false; }
    if (!m_loginForm.isEmpty() && fm->name == m_loginForm) return true;
    const QString title = fm->title.isEmpty() ? fm->name : fm->title;
    if (m_project.loginRequired && !m_user.isValid()) {
        if (why) *why = QStringLiteral("Sign in to open %1.").arg(title);
        return false;
    }
    if (fm->roles.trimmed().isEmpty()) return true;
    if (!m_user.isValid()) { if (why) *why = QStringLiteral("Sign in to open %1.").arg(title); return false; }
    if (hasRole(fm->roles)) return true;
    if (why) *why = QStringLiteral("Your role (%1) cannot open %2.").arg(m_user.role, title);
    return false;
}

QStringList AppRuntime::openableForms() const
{
    QStringList out;
    foreach (const QString &n, formNames()) {
        if (n == m_loginForm && (m_user.isValid() || m_project.loginRequired)) continue;
        if (canOpenForm(n)) out << n;
    }
    return out;
}

QString AppRuntime::homeForm() const
{
    if (isLocked()) return m_loginForm;
    const QString start = m_project.firstPage();
    if (form(start) && canOpenForm(start) && !(start == m_loginForm && m_user.isValid())) return start;
    foreach (const QString &n, openableForms()) if (isPage(n)) return n;
    return m_loginForm.isEmpty() ? start : m_loginForm;
}

void AppRuntime::updateSecurityWidgets()
{
    const int users = m_project.loginRequired || !m_loginForm.isEmpty() ? userCount() : -1;
    for (QHash<QString, QPointer<QWidget> >::const_iterator it = m_widgets.constBegin(); it != m_widgets.constEnd(); ++it) {
        QWidget *w = it.value().data();
        if (UserMenuWidget *mu = qobject_cast<UserMenuWidget *>(w)) {
            mu->setUser(m_user.name, m_user.fullName, m_user.role);
            mu->setKeysVisible(keyOffered(Auth::FaceKey) || keyOffered(Auth::FingerprintKey));
        }
        else if (UserManagerWidget *um = qobject_cast<UserManagerWidget *>(w)) um->refresh();
        else if (LoginPanel *lp = qobject_cast<LoginPanel *>(w)) {
            lp->clearPassword();
            lp->setSignUpAllowed(m_project.allowSignUp);
            if (users == 0) lp->setMode(LoginPanel::FirstAdmin);
            else if (lp->mode() == LoginPanel::FirstAdmin) lp->setMode(LoginPanel::SignIn);
        }
    }
}

bool AppRuntime::login(const QString &user, const QString &password, QString *error)
{
    if (!m_db || !m_db->isOpen()) { if (error) *error = QStringLiteral("The app is not running."); return false; }
    Auth::UserStore store(m_db);
    store.ensure();
    Auth::LoginResult r = store.login(user, password);
    if (!r.ok) {
        if (error) *error = r.error;
        print(QStringLiteral("Sign-in failed for %1").arg(user.trimmed().left(64)));
        return false;
    }
    return enter(r, error);
}

// Somebody was recognised (password, face or fingerprint): open the app for them.
bool AppRuntime::enter(const Auth::LoginResult &r, QString *error)
{
    if (!r.ok) { if (error) *error = r.error; return false; }
    const bool switched = m_user.isValid() && m_user.name.compare(r.user.name, Qt::CaseInsensitive) != 0;
    if (switched) logout();
    m_user = r.user;
    print(QStringLiteral("Signed in as %1 (%2)").arg(m_user.name, m_user.role));
    setStatus(QStringLiteral("Signed in as %1").arg(m_user.fullName.isEmpty() ? m_user.name : m_user.fullName));
    updateSecurityWidgets();
    emit authChanged();
    dispatch(QStringLiteral("app"), QStringLiteral("login"), QVariantList() << m_user.name << m_user.role);
    if (m_currentForm == m_loginForm || !canOpenForm(m_currentForm)) showForm(homeForm());
    if (m_user.mustChange) emit passwordChangeRequired();
    return true;
}

bool AppRuntime::createAccount(const QString &user, const QString &password, const QString &confirm, const QString &fullName, QString *error)
{
    if (!m_db || !m_db->isOpen()) { if (error) *error = QStringLiteral("The app is not running."); return false; }
    Auth::UserStore store(m_db);
    store.ensure();
    const int n = store.count();
    if (n > 0 && !m_project.allowSignUp) {
        if (error) *error = QStringLiteral("New accounts are made by an administrator of this app.");
        return false;
    }
    if (password != confirm) { if (error) *error = QStringLiteral("The two passwords are not the same."); return false; }
    QString role = n == 0 ? QStringLiteral("admin") : m_project.signUpRole.trimmed().toLower();
    if (n > 0 && (role.isEmpty() || role == QLatin1String("admin"))) role = QStringLiteral("user");   // sign-up never makes administrators
    if (!store.addUser(user, password, role, fullName, m_project.minPasswordLength, error)) return false;
    print(n == 0 ? QStringLiteral("Created the administrator account %1").arg(user.trimmed())
                 : QStringLiteral("Created the account %1 (%2)").arg(user.trimmed(), role));
    return login(user, password, error);
}

bool AppRuntime::changePassword(const QString &current, const QString &password, const QString &confirm, QString *error)
{
    if (!m_user.isValid()) { if (error) *error = QStringLiteral("Sign in first."); return false; }
    if (password != confirm) { if (error) *error = QStringLiteral("The two new passwords are not the same."); return false; }
    if (!Auth::UserStore(m_db).changePassword(m_user.name, current, password, m_project.minPasswordLength, error)) return false;
    m_user.mustChange = false;
    setStatus(QStringLiteral("Password changed"));
    updateSecurityWidgets();
    return true;
}

bool AppRuntime::promptChangePassword(bool forced)
{
    if (!m_user.isValid()) { message(QStringLiteral("Sign in first.")); return false; }
    if (m_headless) return false;
    ChangePasswordDialog d(dialogParent(), m_user.name, forced);
    while (d.exec() == QDialog::Accepted) {
        QString err;
        if (changePassword(d.current(), d.newPassword(), d.confirmation(), &err)) {
            message(QStringLiteral("Your password was changed."));
            return true;
        }
        d.showError(err);
    }
    if (forced) logout(QStringLiteral("Signed out: a new password is needed to continue."));
    return false;
}

void AppRuntime::logout(const QString &reason)
{
    if (!m_user.isValid()) return;
    const Auth::User was = m_user;
    dispatch(QStringLiteral("app"), QStringLiteral("logout"), QVariantList() << was.name);
    Auth::UserStore(m_db).log(was.name, QStringLiteral("signed out"));
    m_user = Auth::User();
    closeWindows();                 // nothing of the person's data stays on the screen
    m_history.clear();
    m_historyAt = -1;
    emit historyChanged();
    print(QStringLiteral("Signed out %1").arg(was.name));
    setStatus(reason.isEmpty() ? QStringLiteral("Signed out") : reason);
    updateSecurityWidgets();
    emit authChanged();
    if (!m_loginForm.isEmpty() && (m_project.loginRequired || !canOpenForm(m_currentForm))) {
        m_currentForm = m_loginForm;
        emit formChanged(m_loginForm);
    } else if (!canOpenForm(m_currentForm)) {
        showForm(homeForm());
    }
}

// ---------------------------------------------------------------- face and fingerprint
bool AppRuntime::keyOffered(Auth::KeyKind kind) const
{
    if (!Auth::keysSupported()) return false;
    const QString key = kind == Auth::FaceKey ? QStringLiteral("faceSignIn") : QStringLiteral("fingerprintSignIn");
    for (QHash<QString, WidgetItem>::const_iterator it = m_items.constBegin(); it != m_items.constEnd(); ++it)
        if (it.value().type == QLatin1String("LoginPanel") && it.value().prop(key, false).toBool()) return true;
    return false;
}

bool AppRuntime::hasKey(Auth::KeyKind kind, const QString &user)
{
    const QString u = user.trimmed().isEmpty() ? m_user.name : user.trimmed();
    return !u.isEmpty() && !Auth::UserStore(m_db).keys(kind, u).isEmpty();
}

QString AppRuntime::keyProblem(Auth::KeyKind kind) const
{
#ifdef SGAB_NO_LLM
    Q_UNUSED(kind);
    return QStringLiteral("Face and fingerprint sign-in are part of the LLM edition.");
#else
    QString why;
    if (kind == Auth::FaceKey) {
        if (!m_faceAsker) Face::ready(&why);
        return why;
    }
    const Hello::Status s = Hello::status();
    return s.available ? QString() : s.reason;
#endif
}

#ifndef SGAB_NO_LLM
namespace {

// faces of one account <-> bytes: 128 floats each, little endian
QByteArray packFaces(const QList<Face::Template> &faces)
{
    QByteArray b;
    foreach (const Face::Template &t, faces) foreach (float f, t) {
        quint32 i;
        memcpy(&i, &f, 4);
        uchar le[4];
        qToLittleEndian<quint32>(i, le);
        b.append(reinterpret_cast<const char *>(le), 4);
    }
    return b;
}

QList<Face::Template> unpackFaces(const QByteArray &b)
{
    QList<Face::Template> out;
    for (int at = 0; at + 512 <= b.size(); at += 512) {
        Face::Template t(128);
        for (int i = 0; i < 128; ++i) {
            const quint32 v = qFromLittleEndian<quint32>(reinterpret_cast<const uchar *>(b.constData()) + at + 4 * i);
            memcpy(&t[i], &v, 4);
        }
        out << t;
    }
    return out;
}

// key id length (2 bytes), key id, public key
QByteArray packKey(const Hello::Key &k)
{
    uchar n[2];
    qToBigEndian<quint16>(quint16(k.id.size()), n);
    return QByteArray(reinterpret_cast<const char *>(n), 2) + k.id + k.publicKey;
}

Hello::Key unpackKey(const QByteArray &b)
{
    Hello::Key k;
    if (b.size() < 2) return k;
    const int n = qFromBigEndian<quint16>(reinterpret_cast<const uchar *>(b.constData()));
    k.id = b.mid(2, n);
    k.publicKey = b.mid(2 + n);
    return k;
}

QList<Face::Person> knownFaces(Auth::UserStore &store, const QString &except = QString())
{
    QList<Face::Person> out;
    foreach (const Auth::SignInKey &k, store.keys(Auth::FaceKey)) {
        if (k.user.compare(except, Qt::CaseInsensitive) == 0) continue;
        Face::Person p;
        p.user = k.user;
        p.faces = unpackFaces(k.data);
        out << p;
    }
    return out;
}

Face::State askCamera(const Face::Session &session, const QString &title, QWidget *parent)
{
    Face::FaceDialog d(session, title, parent);
    d.exec();
    return d.result();
}

} // namespace
#endif

bool AppRuntime::loginWithKey(Auth::KeyKind kind, QString *error)
{
    QString err;
    if (!m_db || !m_db->isOpen()) { if (error) *error = QStringLiteral("The app is not running."); return false; }
    if (m_askingKey) return false;          // a second click while the camera or the Windows prompt is open
    bool ok = false;
#ifdef SGAB_NO_LLM
    err = keyProblem(kind);
#else
    if (!keyOffered(kind)) {
        if (error) *error = QStringLiteral("This app does not offer %1 sign-in (Login Panel).").arg(kind == Auth::FaceKey ? QStringLiteral("face") : QStringLiteral("fingerprint"));
        return false;
    }
    m_askingKey = true;
    Auth::UserStore store(m_db);
    QString user;
    err = keyProblem(kind);
    if (!err.isEmpty()) {
        // said below
    } else if (kind == Auth::FaceKey) {
        const QList<Face::Person> people = knownFaces(store);
        if (people.isEmpty()) {
            err = QStringLiteral("No face is set up on this PC yet. Sign in with your password, then open Face and fingerprint in the Account menu.");
        } else if (store.faceBlocked()) {
            err = QStringLiteral("Face sign-in is paused for a few minutes after too many unknown faces. Use your password.");
        } else {
            const Face::Session session(Face::Session::SignIn, people);
            const Face::State s = m_faceAsker ? m_faceAsker(session, m_project.name, dialogParent())
                                              : m_headless ? session.state() : askCamera(session, m_project.name, dialogParent());
            if (s.step == Face::State::Done) user = s.user;
            else err = s.step == Face::State::Failed ? s.instruction : QStringLiteral("Cancelled.");
            if (s.stranger) store.strangerSeen();
        }
    } else {
        QList<Hello::Key> keys;
        QStringList users;
        foreach (const Auth::SignInKey &k, store.keys(Auth::FingerprintKey)) { keys << unpackKey(k.data); users << k.user; }
        QByteArray used;
        if (keys.isEmpty())
            err = QStringLiteral("No fingerprint is set up on this PC yet. Sign in with your password, then open Face and fingerprint in the Account menu.");
        else if (Hello::verify(dialogParent(), keys, &used, &err))
            for (int i = 0; i < keys.size(); ++i) if (keys.at(i).id == used) user = users.at(i);
    }
    m_askingKey = false;
    // the app may have been closed while the camera or the Windows prompt was open
    if (!m_db->isOpen()) return false;
    if (!user.isEmpty()) ok = enter(store.loginWithKey(user, kind), &err);
#endif
    if (!ok) {
        if (error) *error = err;
        print(QStringLiteral("Sign-in failed: %1").arg(err));
    }
    return ok;
}

bool AppRuntime::setUpKey(Auth::KeyKind kind, QWidget *parent, QString *error)
{
    QString err;
    if (!m_user.isValid()) err = QStringLiteral("Sign in first.");
    else if (!keyOffered(kind)) err = QStringLiteral("This app does not offer it (Login Panel).");
    else err = keyProblem(kind);
    bool ok = false;
#ifndef SGAB_NO_LLM
    if (err.isEmpty() && !m_askingKey) {
        m_askingKey = true;
        Auth::UserStore store(m_db);
        const QString user = m_user.name;
        QWidget *over = parent ? parent : dialogParent();
        QByteArray data;
        if (kind == Auth::FaceKey) {
            const Face::Session session(Face::Session::SetUp, knownFaces(store, user));
            const QString title = QStringLiteral("Set up face sign-in");
            const Face::State s = m_faceAsker ? m_faceAsker(session, title, over) : m_headless ? session.state() : askCamera(session, title, over);
            if (s.step == Face::State::Done) data = packFaces(s.faces);
            else err = s.step == Face::State::Failed ? s.instruction : QStringLiteral("Cancelled.");
        } else {
            Hello::Key key;
            if (Hello::create(over, m_project.name, user, &key, &err)) data = packKey(key);
        }
        m_askingKey = false;
        // still the same person? (automatic sign-out may have come in between)
        if (!data.isEmpty() && m_user.name != user) err = QStringLiteral("You were signed out. Sign in and try again.");
        else if (!data.isEmpty()) ok = store.setKey(user, kind, data, &err);
        if (ok) {
            print(QStringLiteral("Set up %1 sign-in for %2").arg(kind == Auth::FaceKey ? QStringLiteral("face") : QStringLiteral("fingerprint"), user));
            updateSecurityWidgets();
        }
    }
#else
    Q_UNUSED(parent);
#endif
    if (!ok && error) *error = err;
    return ok;
}

bool AppRuntime::removeKey(Auth::KeyKind kind)
{
    if (!m_user.isValid()) return false;
    const bool ok = Auth::UserStore(m_db).removeKeys(m_user.name, kind);
    if (ok) updateSecurityWidgets();
    return ok;
}

void AppRuntime::promptSignInKeys(bool passwordKnown)
{
    if (!m_user.isValid()) { message(QStringLiteral("Sign in first.")); return; }
    QList<Auth::KeyKind> offered;
    if (keyOffered(Auth::FaceKey)) offered << Auth::FaceKey;
    if (keyOffered(Auth::FingerprintKey)) offered << Auth::FingerprintKey;
    if (offered.isEmpty() || m_headless) return;
    const QString user = m_user.name;
    SignInKeysDialog::Handlers h;
    if (!passwordKnown) h.confirm = [this, user](const QString &password, QString *error) { return Auth::UserStore(m_db).checkPassword(user, password, error); };
    h.isSetUp = [this](Auth::KeyKind k) { return hasKey(k); };
    h.problem = [this](Auth::KeyKind k) { return keyProblem(k); };
    h.setUp = [this](Auth::KeyKind k, QWidget *parent, QString *error) { return setUpKey(k, parent, error); };
    h.remove = [this](Auth::KeyKind k) { removeKey(k); };
    SignInKeysDialog d(dialogParent(), m_user.fullName.isEmpty() ? m_user.name : m_user.fullName, offered, h);
    connect(this, &AppRuntime::authChanged, &d, &QDialog::reject);       // signed out meanwhile
    d.exec();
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
    foreach (const FormModel &f, m_project.forms)
        foreach (const WidgetItem &w, f.widgets)
            if (!m_started || m_items.contains(w.name.toLower())) n << w.name;
    // widgets created by code
    QStringList created;
    for (QHash<QString, WidgetItem>::const_iterator it = m_items.constBegin(); it != m_items.constEnd(); ++it)
        if (!n.contains(it.value().name)) created << it.value().name;
    created.sort();
    return n + created;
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
    QMessageBox::information(dialogParent(), title.isEmpty() ? m_project.name : title, text);
}

bool AppRuntime::confirm(const QString &text, const QString &title)
{
    if (m_headless) return m_answers.isEmpty() ? true : m_answers.dequeue().toBool();
    return QMessageBox::question(dialogParent(), title.isEmpty() ? m_project.name : title, text, QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes;
}

QString AppRuntime::input(const QString &prompt, const QString &def, const QString &title, bool *ok)
{
    if (m_headless) {
        if (ok) *ok = true;
        return m_answers.isEmpty() ? def : m_answers.dequeue().toString();
    }
    bool accepted = false;
    QString r = QInputDialog::getText(dialogParent(), title.isEmpty() ? m_project.name : title, prompt, QLineEdit::Normal, def, &accepted);
    if (ok) *ok = accepted;
    return r;
}

QString AppRuntime::openFile(const QString &filter, const QString &title)
{
    if (m_headless) return m_answers.isEmpty() ? QString() : m_answers.dequeue().toString();
    return QFileDialog::getOpenFileName(dialogParent(), title.isEmpty() ? QStringLiteral("Open") : title, QString(), filter);
}

QString AppRuntime::saveFile(const QString &filter, const QString &defaultName)
{
    if (m_headless) return m_answers.isEmpty() ? QString() : m_answers.dequeue().toString();
    return QFileDialog::getSaveFileName(dialogParent(), QStringLiteral("Save"), defaultName, filter);
}

QString AppRuntime::scanQr(const QString &title)
{
    if (m_headless) return m_answers.isEmpty() ? QString() : m_answers.dequeue().toString();
    QrScanDialog d(title, dialogParent());
    return d.exec() == QDialog::Accepted ? d.text() : QString();
}

void AppRuntime::setStatus(const QString &text)
{
    emit statusMessage(text);
}

void AppRuntime::quit()
{
    if (m_headless || !isBusy()) { emit quitRequested(); return; }
    // Asked for by a handler, perhaps with dialogs open: close them, let the code come to its end, then quit
    if (m_quitting) return;
    m_quitting = true;
    closeWindows();
    QTimer::singleShot(0, this, [this]() { tryQuit(); });
}

void AppRuntime::tryQuit()
{
    if (isBusy()) { QTimer::singleShot(20, this, [this]() { tryQuit(); }); return; }
    m_quitting = false;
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
    bool ok = Importer::writeWorkbook(path, wb, error);
    if (ok) print(QStringLiteral("Exported %1 sheet(s) to %2").arg(wb.sheets.size()).arg(path));
    return ok;
}

void AppRuntime::showReport(const ReportBuilder &report)
{
    m_lastReportHtml = report.toHtml(true);
    emit reportShown(m_lastReportHtml);
    if (m_headless) return;
    ReportWindow *w = new ReportWindow(report, dialogParent());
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
    const Project &project = runtime->project();
    const bool sidebar = project.navigation == QLatin1String("sidebar"), menu = project.navigation == QLatin1String("menu");
    if (sidebar || menu || project.historyButtons) {
        m_nav = new NavBar(sidebar ? NavBar::Sidebar : menu ? NavBar::TopMenu : NavBar::HistoryOnly, project.name, project.navigationColor, project.historyButtons, central);
        connect(m_nav, &NavBar::requested, this, [this](const QString &form) { m_runtime->showForm(form); });
        connect(m_nav, &NavBar::backRequested, this, [this]() { m_runtime->go(-1); });
        connect(m_nav, &NavBar::forwardRequested, this, [this]() { m_runtime->go(1); });
    }
    for (int by = -1; by <= 1; by += 2) {
        QAction *a = new QAction(this);
        a->setShortcuts(QList<QKeySequence>() << QKeySequence(by < 0 ? Qt::ALT + Qt::Key_Left : Qt::ALT + Qt::Key_Right) << QKeySequence(by < 0 ? Qt::Key_Back : Qt::Key_Forward));
        connect(a, &QAction::triggered, this, [this, by]() { m_runtime->go(by); });
        addAction(a);
    }
    m_tabs = new QTabBar(central);
    m_tabs->setDocumentMode(true);
    m_stack = new QStackedWidget(central);
    int maxW = 400, maxH = 300;
    foreach (const QString &name, runtime->formNames()) {
        QWidget *f = runtime->form(name);
        if (!f || !runtime->isPage(name)) continue;      // windows and dialogs open on their own
        m_pages << name;
        m_stack->addWidget(new FormArea(runtime, name, m_stack));
        maxW = qMax(maxW, f->width());
        maxH = qMax(maxH, f->height());
    }
    if (sidebar) {
        QHBoxLayout *h = new QHBoxLayout;
        h->setSpacing(0);
        h->addWidget(m_nav);
        h->addWidget(m_stack, 1);
        l->addLayout(h, 1);
        maxW += m_nav->width();
    } else if (menu) {
        l->addWidget(m_nav);
        maxH += 40;
        l->addWidget(m_stack, 1);
    } else {
        QHBoxLayout *h = new QHBoxLayout;
        h->setSpacing(0);
        if (m_nav) h->addWidget(m_nav);
        h->addWidget(m_tabs, 1);
        if (m_nav) h->addStretch(0);
        l->addLayout(h);
        l->addWidget(m_stack, 1);
    }
    setCentralWidget(central);
    connect(m_tabs, &QTabBar::currentChanged, this, [this](int i) {
        if (i >= 0 && i < m_tabForms.size() && m_runtime->currentForm() != m_tabForms.at(i)) m_runtime->showForm(m_tabForms.at(i));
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
    m_dataActions << appMenu->addAction(QStringLiteral("Import Excel / CSV..."), this, SLOT(importExcel()));
    m_dataActions << appMenu->addAction(QStringLiteral("Export all data to Excel..."), this, SLOT(exportAll()));
    appMenu->addSeparator();
    m_dataActions << appMenu->addAction(QStringLiteral("Data analysis report..."), this, SLOT(analysisReport()));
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
        m_dataActions << aiAct;
    }
    if (runtime->loginRequired() || !runtime->loginForm().isEmpty()) {
        m_accountMenu = menuBar()->addMenu(QStringLiteral("A&ccount"));
        connect(m_accountMenu, &QMenu::aboutToShow, this, [this]() {
            m_accountMenu->clear();
            const Auth::User u = m_runtime->currentUser();
            if (!u.isValid()) {
                m_accountMenu->addAction(QStringLiteral("Not signed in"))->setEnabled(false);
                return;
            }
            m_accountMenu->addAction(QStringLiteral("Signed in as %1 (%2)").arg(u.fullName.isEmpty() ? u.name : u.fullName, u.role))->setEnabled(false);
            m_accountMenu->addSeparator();
            m_accountMenu->addAction(QStringLiteral("Change password..."), this, [this]() { changePassword(false); });
            if (m_runtime->keyOffered(Auth::FaceKey) || m_runtime->keyOffered(Auth::FingerprintKey))
                m_accountMenu->addAction(QStringLiteral("Face and fingerprint..."), this, [this]() { m_runtime->promptSignInKeys(); });
            if (u.isAdmin()) m_accountMenu->addAction(QStringLiteral("Manage users..."), this, SLOT(manageUsers()));
            m_accountMenu->addSeparator();
            m_accountMenu->addAction(QStringLiteral("Sign out"), this, [this]() { m_runtime->logout(); });
        });
    }
    if (runtime->project().autoSignOutMinutes > 0) {
        m_idle = new QTimer(this);
        m_idle->setSingleShot(true);
        m_idle->setInterval(runtime->project().autoSignOutMinutes * 60 * 1000);
        connect(m_idle, &QTimer::timeout, this, [this]() {
            if (m_runtime->isSignedIn())
                m_runtime->logout(QStringLiteral("Signed out after %1 minutes without activity").arg(m_runtime->project().autoSignOutMinutes));
        });
        qApp->installEventFilter(this);
        m_idle->start();
    }
    bool hasWindows = false;
    foreach (const FormModel &f, runtime->project().forms) if (f.opensAs == QLatin1String("window") && !runtime->isPage(f.name)) hasWindows = true;
    if (hasWindows) {
        QMenu *windows = menuBar()->addMenu(QStringLiteral("&Window"));
        connect(windows, &QMenu::aboutToShow, this, [this, windows]() {
            windows->clear();
            const QStringList open = m_runtime->openForms();
            foreach (const QString &n, open)
                windows->addAction(m_runtime->formWindow(n)->windowTitle(), this, [this, n]() {
                    if (QWidget *w = m_runtime->formWindow(n)) { w->showNormal(); w->raise(); w->activateWindow(); }
                });
            if (open.isEmpty()) windows->addAction(QStringLiteral("No other window is open"))->setEnabled(false);
            windows->addSeparator();
            windows->addAction(QStringLiteral("Close all windows"), this, [this]() { m_runtime->closeWindows(true); })->setEnabled(!open.isEmpty());
        });
    }
    QMenu *help = menuBar()->addMenu(QStringLiteral("&Help"));
    help->addAction(QStringLiteral("About"), this, SLOT(about()));

    connect(runtime, SIGNAL(output(QString,bool)), this, SLOT(onOutput(QString,bool)));
    connect(runtime, SIGNAL(formChanged(QString)), this, SLOT(onFormChanged(QString)));
    connect(runtime, &AppRuntime::historyChanged, this, &RuntimeWindow::updateHistory);
    connect(runtime, &AppRuntime::pageTitleChanged, this, [this](const QString &name) { rebuildTabs(); if (name == m_runtime->currentForm()) onFormChanged(name); });
    connect(runtime, SIGNAL(statusMessage(QString)), statusBar(), SLOT(showMessage(QString)));
    connect(runtime, SIGNAL(quitRequested()), this, SLOT(close()));
    connect(runtime, SIGNAL(authChanged()), this, SLOT(onAuthChanged()));
    connect(runtime, &AppRuntime::passwordChangeRequired, this, [this]() { QTimer::singleShot(0, this, [this]() { changePassword(true); }); });
    rebuildTabs();
    foreach (const QString &line, runtime->outputLog()) m_console->appendPlainText(line);
    onFormChanged(runtime->currentForm());
    resize(qMin(maxW + 40, 1600), qMin(maxH + 90 + (m_consoleDock->isVisible() ? 150 : 0), 1000));
    statusBar()->showMessage(QStringLiteral("Ready"));
    if (m_nav) m_stack->setFocus();          // the first page, not the first button of the navigation
}

void RuntimeWindow::closeEvent(QCloseEvent *e)
{
    // code of the app is still running, or a window wants to stay open (unsaved work)
    if (m_runtime->isBusy()) { e->ignore(); m_runtime->quit(); return; }
    if (!m_runtime->closeWindows(true)) { e->ignore(); return; }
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

void RuntimeWindow::rebuildTabs()
{
    const bool block = m_tabs->blockSignals(true);
    while (m_tabs->count() > 0) m_tabs->removeTab(0);
    m_tabForms.clear();
    if (!m_runtime->isLocked())
        foreach (const QString &name, m_runtime->openableForms()) if (m_pages.contains(name)) m_tabForms << name;
    foreach (const QString &name, m_tabForms) {
        QWidget *f = m_runtime->form(name);
        m_tabs->addTab(f && !f->windowTitle().isEmpty() ? f->windowTitle() : name);
    }
    int cur = m_tabForms.indexOf(m_runtime->currentForm());
    if (cur >= 0) m_tabs->setCurrentIndex(cur);
    m_tabs->blockSignals(block);
    m_tabs->setVisible(m_runtime->project().navigation == QLatin1String("tabs") && m_tabForms.size() > 1);
    if (m_nav) {
        QList<NavBar::Item> items;
        if (!m_runtime->isLocked())
            foreach (const QString &name, m_runtime->openableForms())
                foreach (const FormModel &f, m_runtime->project().forms)
                    if (f.name == name && f.isInMenu()) items << NavBar::Item(f.name, m_runtime->formTitle(f.name).isEmpty() ? f.name : m_runtime->formTitle(f.name), f.icon, f.menuGroup);
        m_nav->setItems(items);
        m_nav->setVisible(!m_runtime->isLocked());
        m_nav->setCurrent(m_runtime->currentForm());
        updateHistory();
    }
    foreach (QAction *a, m_dataActions) a->setEnabled(!m_runtime->isLocked());
    if (m_aiDock && m_runtime->isLocked()) m_aiDock->hide();
}

void RuntimeWindow::onAuthChanged()
{
    rebuildTabs();
    onFormChanged(m_runtime->currentForm());
    if (m_idle) m_idle->start();
}

void RuntimeWindow::changePassword(bool forced)
{
    m_runtime->promptChangePassword(forced);
}

void RuntimeWindow::manageUsers()
{
    if (!m_runtime->currentUser().isAdmin()) return;
    QDialog d(this);
    d.setWindowTitle(QStringLiteral("Users of %1").arg(m_runtime->project().name));
    QVBoxLayout *l = new QVBoxLayout(&d);
    UserManagerWidget *um = new UserManagerWidget(&d);
    um->setRoles(m_runtime->project().roles());
    AppRuntime *rt = m_runtime;
    um->setContext(m_runtime->database(), [rt]() { return rt->currentUser(); }, m_runtime->project().minPasswordLength);
    l->addWidget(um);
    d.resize(760, 460);
    d.exec();
}

bool RuntimeWindow::eventFilter(QObject *o, QEvent *e)
{
    if (m_idle) {
        switch (e->type()) {
        case QEvent::KeyPress: case QEvent::MouseButtonPress: case QEvent::Wheel: case QEvent::MouseMove:
            m_idle->start();
            break;
        default: break;
        }
    }
    return QMainWindow::eventFilter(o, e);
}

void RuntimeWindow::updateHistory()
{
    if (m_nav) m_nav->setHistory(m_runtime->historyTitle(-1), m_runtime->historyTitle(1));
}

void RuntimeWindow::onFormChanged(const QString &name)
{
    const QStringList names = m_pages;
    int i = names.indexOf(name);
    if (i < 0) return;
    m_stack->setCurrentIndex(i);
    if (m_nav) m_nav->setCurrent(name);
    const int ti = m_tabForms.indexOf(name);
    if (ti >= 0 && m_tabs->currentIndex() != ti) m_tabs->setCurrentIndex(ti);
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
    if (!m_aiDock || m_runtime->isLocked()) return 0;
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

QImage RuntimeWindow::picture()
{
    QList<QWidget *> windows;
    foreach (const QString &n, m_runtime->openForms()) if (QWidget *w = m_runtime->formWindow(n)) if (w->isVisible()) windows << w;
    const QImage main = grab().toImage();
    const qreal dpr = main.devicePixelRatio();
    const int bar = 32;
    QRect all = rect();
    QList<QRect> places;
    foreach (QWidget *w, windows) {
        // where it is on the screen, moved so that all of it is seen
        QRect g(w->mapToGlobal(QPoint(0, 0)) - mapToGlobal(QPoint(0, 0)), w->size());
        g.adjust(0, -bar, 0, 0);
        g.moveLeft(qMax(12, g.left()));
        g.moveTop(qMax(12, g.top()));
        places << g;
        all |= g.adjusted(0, 0, 24, 24);
    }
    QImage out(all.size() * dpr, QImage::Format_ARGB32_Premultiplied);
    out.setDevicePixelRatio(dpr);
    out.fill(palette().color(QPalette::Mid));
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.drawImage(0, 0, main);
    for (int i = 0; i < windows.size(); ++i) {
        const QRect g = places.at(i);
        if (static_cast<QDialog *>(windows.at(i))->isModal()) p.fillRect(rect(), QColor(15, 23, 42, 60));     // the main window waits
        p.setPen(Qt::NoPen);
        for (int k = 10; k > 0; --k) { p.setBrush(QColor(0, 0, 0, 7)); p.drawRoundedRect(g.adjusted(-k, -k + 4, k, k + 4), 8 + k, 8 + k); }
        p.setBrush(palette().color(QPalette::Window));
        p.setPen(palette().color(QPalette::Mid));
        p.drawRoundedRect(g.adjusted(-1, -1, 0, 0), 8, 8);
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(QRect(g.left() + 12, g.top(), g.width() - 60, bar), Qt::AlignVCenter | Qt::AlignLeft, windows.at(i)->windowTitle());
        p.drawText(QRect(g.right() - 36, g.top(), 28, bar), Qt::AlignCenter, QString(QChar(0x2715)));
        p.drawImage(g.left(), g.top() + bar, windows.at(i)->grab().toImage());
    }
    return out;
}
