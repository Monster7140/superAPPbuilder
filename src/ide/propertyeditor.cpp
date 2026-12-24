#include "theme.h"
#include "propertyeditor.h"
#include "database.h"
#include "griddialogs.h"
#include "widgetregistry.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegExpValidator>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include "iconset.h"

PropertyEditor::PropertyEditor(QWidget *parent) : QWidget(parent)
{
    QVBoxLayout *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    m_header = new QLabel(this);
    m_header->setObjectName(QStringLiteral("propertyHeader"));
    m_header->setWordWrap(true);
    l->addWidget(m_header);
    m_tree = new QTreeWidget(this);
    m_tree->setColumnCount(2);
    m_tree->setHeaderLabels(QStringList() << tr("Property") << tr("Value"));
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_tree->header()->setStretchLastSection(true);
    m_tree->setColumnWidth(0, 110);
    m_tree->setObjectName(QStringLiteral("propertyTree"));
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIndentation(10);
    m_tree->setAlternatingRowColors(false);
    m_tree->setColumnWidth(0, 116);
    m_tree->setSelectionMode(QAbstractItemView::NoSelection);
    m_tree->setFocusPolicy(Qt::NoFocus);
    l->addWidget(m_tree, 1);
}

void PropertyEditor::setContext(Project *project, Database *db)
{
    m_project = project;
    m_db = db;
}

FormModel *PropertyEditor::form() const
{
    return m_project ? m_project->form(m_formName) : 0;
}

QList<WidgetItem *> PropertyEditor::items() const
{
    QList<WidgetItem *> l;
    FormModel *f = form();
    if (!f) return l;
    foreach (const QString &id, m_ids) if (WidgetItem *it = f->find(id)) l << it;
    return l;
}

void PropertyEditor::showItems(const QString &formName, const QStringList &ids)
{
    m_formName = formName;
    m_ids = ids;
    refresh();
}

QTreeWidgetItem *PropertyEditor::group(const QString &name)
{
    QTreeWidgetItem *g = m_groups.value(name);
    if (g) return g;
    g = new QTreeWidgetItem(m_tree, QStringList() << name);
    g->setFirstColumnSpanned(true);
    QFont f = g->font(0);
    f.setBold(true);
    g->setFont(0, f);
    g->setExpanded(true);
    m_groups.insert(name, g);
    return g;
}

void PropertyEditor::addRow(QTreeWidgetItem *parent, const QString &label, QWidget *editor, const QString &tip)
{
    QTreeWidgetItem *it = new QTreeWidgetItem(parent, QStringList() << label);
    it->setToolTip(0, tip.isEmpty() ? label : tip);
    if (editor) {
        editor->setToolTip(tip);
        editor->setAutoFillBackground(true);
        m_tree->setItemWidget(it, 1, editor);
    }
}

void PropertyEditor::emitChange(const QString &key, const QVariant &value, bool forForm)
{
    if (m_loading) return;
    if (forForm) emit formPropertyChanged(key, value);
    else emit widgetPropertyChanged(key, value);
}

QStringList PropertyEditor::columnOptions() const
{
    QStringList cols;
    QList<WidgetItem *> l = items();
    if (l.isEmpty() || !m_db) return cols;
    QString table = l.first()->prop(QStringLiteral("bindTable")).toString();
    if (!table.isEmpty() && m_db->hasTable(table)) cols = m_db->columnNames(table);
    return cols;
}

static QString editLongText(QWidget *parent, const QString &title, const QString &text, bool sql, Database *db)
{
    QDialog d(parent);
    d.setWindowTitle(title);
    d.resize(640, sql ? 480 : 360);
    QVBoxLayout *l = new QVBoxLayout(&d);
    QPlainTextEdit *e = new QPlainTextEdit(&d);
    QFont f(QStringLiteral("Consolas"));
    f.setStyleHint(QFont::TypeWriter);
    e->setFont(f);
    e->setPlainText(text);
    l->addWidget(e, 2);
    QTableWidget *result = 0;
    QLabel *status = 0;
    if (sql) {
        QHBoxLayout *h = new QHBoxLayout;
        QPushButton *test = new QPushButton(QObject::tr("Test query"), &d);
        status = new QLabel(&d);
        h->addWidget(test);
        h->addWidget(status, 1);
        if (db) {
            QLabel *tables = new QLabel(QObject::tr("Tables: %1").arg(db->tables().join(QStringLiteral(", "))), &d);
            tables->setWordWrap(true);
            l->addWidget(tables);
        }
        l->addLayout(h);
        result = new QTableWidget(&d);
        l->addWidget(result, 2);
        QObject::connect(test, &QPushButton::clicked, &d, [e, result, status, db]() {
            if (!db) return;
            QString q = e->toPlainText().trimmed();
            if (!Database::isReadOnlySql(q)) { status->setText(QObject::tr("<span style='color:%1'>Only SELECT queries can be tested here.</span>").arg(Theme::hex(QStringLiteral("danger")))); return; }
            QueryResult r = db->query(q + (q.contains(QStringLiteral("limit"), Qt::CaseInsensitive) ? QString() : QStringLiteral(" LIMIT 50")));
            if (!r.ok()) { status->setText(QStringLiteral("<span style='color:%2'>%1</span>").arg(r.error.toHtmlEscaped(), Theme::hex(QStringLiteral("danger")))); return; }
            status->setText(QObject::tr("%1 row(s) shown").arg(r.rows.size()));
            result->clear();
            result->setColumnCount(r.columns.size());
            result->setHorizontalHeaderLabels(r.columns);
            result->setRowCount(r.rows.size());
            for (int i = 0; i < r.rows.size(); ++i)
                for (int c = 0; c < r.columns.size(); ++c)
                    result->setItem(i, c, new QTableWidgetItem(r.rows.at(i).value(c).toString()));
        });
    }
    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
    QObject::connect(bb, SIGNAL(accepted()), &d, SLOT(accept()));
    QObject::connect(bb, SIGNAL(rejected()), &d, SLOT(reject()));
    l->addWidget(bb);
    if (d.exec() != QDialog::Accepted) return text;
    return e->toPlainText();
}

QWidget *PropertyEditor::makeEditor(const QString &key, const QString &type, const QVariant &value, const QStringList &options, bool forForm)
{
    QWidget *host = m_tree;
    if (type == QLatin1String("bool")) {
        QCheckBox *c = new QCheckBox(host);
        c->setChecked(value.toBool());
        connect(c, &QCheckBox::toggled, this, [this, key, forForm](bool v) { emitChange(key, v, forForm); });
        return c;
    }
    if (type == QLatin1String("int")) {
        QSpinBox *s = new QSpinBox(host);
        s->setRange(key == QLatin1String("x") || key == QLatin1String("y") ? -5000 : (key == QLatin1String("minimum") || key == QLatin1String("value") ? -1000000000 : 0), 1000000000);
        s->setValue(value.toInt());
        s->setKeyboardTracking(false);
        s->setFrame(false);
        connect(s, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), this, [this, key, forForm](int v) { emitChange(key, v, forForm); });
        return s;
    }
    if (type == QLatin1String("double")) {
        QDoubleSpinBox *s = new QDoubleSpinBox(host);
        s->setRange(-1e15, 1e15);
        s->setDecimals(4);
        s->setValue(value.toDouble());
        s->setKeyboardTracking(false);
        s->setFrame(false);
        connect(s, static_cast<void (QDoubleSpinBox::*)(double)>(&QDoubleSpinBox::valueChanged), this, [this, key, forForm](double v) { emitChange(key, v, forForm); });
        return s;
    }
    if (type == QLatin1String("enum") || type == QLatin1String("table") || type == QLatin1String("column") ||
        type == QLatin1String("form") || type == QLatin1String("widget")) {
        QComboBox *c = new QComboBox(host);
        QStringList opts = options;
        if (type == QLatin1String("table") && m_db) opts = m_db->tables();
        if (type == QLatin1String("column")) opts = columnOptions();
        if (type == QLatin1String("form") && m_project) foreach (const FormModel &f, m_project->forms) opts << f.name;
        if (type == QLatin1String("widget") && m_project) opts = m_project->widgetNames();
        const bool editable = type != QLatin1String("enum");
        c->setEditable(editable);
        if (editable) c->addItem(QString());
        c->addItems(opts);
        c->setFrame(false);
        QString v = value.toString();
        int idx = c->findText(v);
        if (idx < 0 && !v.isEmpty()) { c->addItem(v); idx = c->count() - 1; }
        c->setCurrentIndex(qMax(0, idx));
        if (editable) {
            connect(c, static_cast<void (QComboBox::*)(int)>(&QComboBox::activated), this, [this, key, forForm, c](int) { emitChange(key, c->currentText(), forForm); });
            connect(c->lineEdit(), &QLineEdit::editingFinished, this, [this, key, forForm, c]() { emitChange(key, c->currentText(), forForm); });
        } else {
            connect(c, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this, [this, key, forForm, c](int) { emitChange(key, c->currentText(), forForm); });
        }
        return c;
    }
    if (type == QLatin1String("icon")) {
        // the built-in line icons, with a preview of each
        QComboBox *c = new QComboBox(host);
        c->setEditable(true);
        c->setFrame(false);
        c->setIconSize(QSize(16, 16));
        c->setMaxVisibleItems(18);
        const QColor ink = Theme::color(QStringLiteral("text"));
        c->addItem(QString());
        foreach (const QString &n, IconSet::names()) c->addItem(IconSet::icon(n, ink), n);
        QString v = value.toString();
        int idx = c->findText(v);
        if (idx < 0 && !v.isEmpty()) { c->addItem(v); idx = c->count() - 1; }
        c->setCurrentIndex(qMax(0, idx));
        connect(c, static_cast<void (QComboBox::*)(int)>(&QComboBox::activated), this, [this, key, forForm, c](int) { emitChange(key, c->currentText(), forForm); });
        connect(c->lineEdit(), &QLineEdit::editingFinished, this, [this, key, forForm, c]() { emitChange(key, c->currentText(), forForm); });
        return c;
    }
    if (type == QLatin1String("color")) {
        QWidget *w = new QWidget(host);
        QHBoxLayout *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(2);
        QPushButton *b = new QPushButton(w);
        QString v = value.toString();
        auto paint = [b](const QString &c) {
            b->setText(c.isEmpty() ? QObject::tr("(default)") : c);
            b->setStyleSheet(c.isEmpty() ? QString() : QStringLiteral("QPushButton { background: %1; color: %2; border: 1px solid #999; }")
                                 .arg(c, QColor(c).lightness() > 140 ? QStringLiteral("black") : QStringLiteral("white")));
        };
        paint(v);
        QToolButton *clear = new QToolButton(w);
        clear->setText(QStringLiteral("x"));
        clear->setToolTip(tr("Use the default color"));
        h->addWidget(b, 1);
        h->addWidget(clear);
        connect(b, &QPushButton::clicked, this, [this, key, forForm, b, paint]() {
            QColor c = QColorDialog::getColor(QColor(b->text().startsWith('#') ? b->text() : QStringLiteral("#ffffff")), this);
            if (!c.isValid()) return;
            paint(c.name());
            emitChange(key, c.name(), forForm);
        });
        connect(clear, &QToolButton::clicked, this, [this, key, forForm, paint]() { paint(QString()); emitChange(key, QString(), forForm); });
        return w;
    }
    // string-like editors with an optional "..." button
    QWidget *w = new QWidget(host);
    QHBoxLayout *h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(2);
    QLineEdit *e = new QLineEdit(w);
    e->setFrame(false);
    QString text = type == QLatin1String("list") ? value.toStringList().join(QStringLiteral("; ")) : value.toString();
    e->setText(type == QLatin1String("text") ? text.section('\n', 0, 0) : text);
    e->setCursorPosition(0);
    h->addWidget(e, 1);
    if (key == QLatin1String("name"))
        e->setValidator(new QRegExpValidator(QRegExp(QStringLiteral("[A-Za-z_][A-Za-z0-9_]*")), e));
    const bool multi = type == QLatin1String("text") && text.contains('\n');
    if (multi) e->setReadOnly(true);
    if (type == QLatin1String("list")) {
        connect(e, &QLineEdit::editingFinished, this, [this, key, forForm, e]() {
            QStringList l;
            foreach (const QString &s, e->text().split(';')) if (!s.trimmed().isEmpty()) l << s.trimmed();
            emitChange(key, l, forForm);
        });
    } else if (!multi) {
        connect(e, &QLineEdit::editingFinished, this, [this, key, forForm, e]() {
            if (e->isModified()) { e->setModified(false); emitChange(key, e->text(), forForm); }
        });
    }
    if (type == QLatin1String("text") || type == QLatin1String("sql") || type == QLatin1String("list") || type == QLatin1String("file") || type == QLatin1String("files")) {
        QToolButton *more = new QToolButton(w);
        more->setText(QStringLiteral("..."));
        more->setProperty("sgabKey", key);
        h->addWidget(more);
        QVariant full = value;
        connect(more, &QToolButton::clicked, this, [this, key, type, forForm, e, full]() mutable {
            if (type == QLatin1String("file")) {
                QString p = QFileDialog::getOpenFileName(this, tr("Choose file"), e->text());
                if (p.isEmpty()) return;
                e->setText(p);
                emitChange(key, p, forForm);
                return;
            }
            if (type == QLatin1String("files")) {
                QStringList ps = QFileDialog::getOpenFileNames(this, tr("Choose one or more Excel / CSV files"), e->text().split(';').value(0),
                                                               tr("Excel and CSV files (*.xlsx *.xlsm *.csv *.tsv *.txt);;All files (*)"));
                if (ps.isEmpty()) return;
                QString p = ps.join(QLatin1Char(';'));
                e->setText(p);
                emitChange(key, p, forForm);
                return;
            }
            if (type == QLatin1String("list")) {
                QString t = editLongText(this, tr("Items (one per line)"), full.toStringList().join('\n'), false, m_db);
                QStringList l;
                foreach (const QString &s, t.split('\n')) if (!s.trimmed().isEmpty()) l << s.trimmed();
                full = l;
                e->setText(l.join(QStringLiteral("; ")));
                emitChange(key, l, forForm);
                return;
            }
            if (key == QLatin1String("columnSettings") || key == QLatin1String("conditionalFormats")) {
                // both texts in one window, with the columns of the bound table
                const QStringList names = columnOptions();
                const QList<WidgetItem *> sel = items();
                if (!names.isEmpty() && !sel.isEmpty()) {
                    const QString columns = sel.first()->prop(QStringLiteral("columnSettings")).toString(), rules = sel.first()->prop(QStringLiteral("conditionalFormats")).toString();
                    QStringList types;
                    foreach (const ColumnDef &c, m_db->columns(sel.first()->prop(QStringLiteral("bindTable")).toString())) if (names.contains(c.name)) types << c.type;
                    GridColumnsDialog d(names, types, columns, rules, this);
                    const QString columns0 = d.columnSettings(), rules0 = d.conditionalFormats();       // as the window writes them
                    if (d.exec() != QDialog::Accepted) return;
                    const bool one = d.columnSettings() != columns0, two = d.conditionalFormats() != rules0;
                    if (one) emitChange(QStringLiteral("columnSettings"), d.columnSettings(), forForm);
                    if (two) emitChange(QStringLiteral("conditionalFormats"), d.conditionalFormats(), forForm);
                    if (one || two) QTimer::singleShot(0, this, [this]() { refresh(); });     // this button goes away with it
                    return;
                }
            }
            QString cur = full.toString();
            QString t = editLongText(this, type == QLatin1String("sql") ? tr("SQL query") : tr("Edit %1").arg(key), cur, type == QLatin1String("sql"), m_db);
            if (t == cur) return;
            full = t;
            e->setText(t.section('\n', 0, 0));
            emitChange(key, t, forForm);
        });
    }
    return w;
}

void PropertyEditor::refresh()
{
    m_loading = true;
    m_tree->clear();
    m_groups.clear();
    m_x = m_y = m_w = m_h = 0;
    FormModel *f = form();
    QList<WidgetItem *> sel = items();
    if (!f) {
        m_header->setText(tr("No form"));
        m_loading = false;
        return;
    }
    if (sel.isEmpty()) {
        m_header->setText(tr("Form  %1").arg(f->name));
        QTreeWidgetItem *g = group(tr("Form"));
        addRow(g, tr("name"), makeEditor(QStringLiteral("name"), QStringLiteral("string"), f->name, QStringList(), true), tr("Form name used by scripts (app.showForm)"));
        addRow(g, tr("title"), makeEditor(QStringLiteral("title"), QStringLiteral("string"), f->title, QStringList(), true), tr("Tab / window title"));
        addRow(g, tr("opensAs"), makeEditor(QStringLiteral("opensAs"), QStringLiteral("enum"), f->opensAs, FormModel::openModes(), true),
               tr("page: a page of the main window. window: a window of its own that stays open next to the others. "
                  "dialog: a pop-up window that must be closed before the app continues."));
        addRow(g, tr("width"), makeEditor(QStringLiteral("width"), QStringLiteral("int"), f->width, QStringList(), true));
        addRow(g, tr("height"), makeEditor(QStringLiteral("height"), QStringLiteral("int"), f->height, QStringList(), true));
        addRow(g, tr("background"), makeEditor(QStringLiteral("background"), QStringLiteral("color"), f->background, QStringList(), true));
        addRow(g, tr("roles"), makeEditor(QStringLiteral("roles"), QStringLiteral("string"), f->roles, QStringList(), true),
               tr("Sign-in: comma-separated roles that may open this form, e.g. admin, manager. Empty = every signed-in user."));
        if (!f->isPage()) {
            QTreeWidgetItem *wg = group(tr("Window"));
            QStringList buttons;
            buttons << QString();
            foreach (const WidgetItem &w, f->widgets) if (w.type.contains(QLatin1String("Button"))) buttons << w.name;
            addRow(wg, tr("resizable"), makeEditor(QStringLiteral("resizable"), QStringLiteral("bool"), f->resizable, QStringList(), true), tr("People may change the size of the window"));
            addRow(wg, tr("acceptButton"), makeEditor(QStringLiteral("acceptButton"), QStringLiteral("enum"), f->acceptButton, buttons, true), tr("The button that the Enter key presses"));
            addRow(wg, tr("cancelButton"), makeEditor(QStringLiteral("cancelButton"), QStringLiteral("enum"), f->cancelButton, buttons, true),
                   tr("The button that the Esc key presses. Empty: Esc closes a dialog without a result."));
        }
        QTreeWidgetItem *nav = group(tr("Navigation"));
        addRow(nav, tr("inMenu"), makeEditor(QStringLiteral("inMenu"), QStringLiteral("enum"), f->inMenu.isEmpty() ? QStringLiteral("auto") : f->inMenu,
                                             QStringList() << QStringLiteral("auto") << QStringLiteral("yes") << QStringLiteral("no"), true),
               tr("Shown in the tabs, sidebar or menu of the app. auto: pages are, windows and dialogs are not."));
        addRow(nav, tr("icon"), makeEditor(QStringLiteral("icon"), QStringLiteral("icon"), f->icon, QStringList(), true), tr("Icon in the sidebar or menu"));
        addRow(nav, tr("menuGroup"), makeEditor(QStringLiteral("menuGroup"), QStringLiteral("string"), f->menuGroup, QStringList(), true),
               tr("Heading above the form in the sidebar; the name of the drop-down menu in the top menu"));
        QTreeWidgetItem *ev = group(tr("Events"));
        const QString fname = f->name;
        auto event = [&](const QString &name, const QString &tip) {
            QPushButton *b = new QPushButton(fname + QLatin1Char('_') + name, m_tree);
            b->setStyleSheet(QStringLiteral("text-align: left; padding: 2px 6px;"));
            connect(b, &QPushButton::clicked, this, [this, fname, name]() { emit editHandlerRequested(fname, name); });
            addRow(ev, name, b, tip);
        };
        event(QStringLiteral("load"), tr("Runs once, when the app starts"));
        event(QStringLiteral("opened"), tr("Runs each time the form is shown; value is what the caller passed on"));
        if (!f->isPage()) {
            event(QStringLiteral("closing"), tr("Runs before the window closes; app.keepOpen() keeps it open"));
            event(QStringLiteral("closed"), tr("Runs after the window closed; value is its result"));
        }
        m_loading = false;
        return;
    }
    WidgetItem *first = sel.first();
    bool sameType = true;
    foreach (WidgetItem *it, sel) if (it->type != first->type) sameType = false;
    const WidgetType *t = WidgetRegistry::instance().type(first->type);
    if (sel.size() == 1) m_header->setText(QStringLiteral("%1  :  %2").arg(first->name, t ? t->displayName : first->type));
    else m_header->setText(tr("%1 widgets selected%2").arg(sel.size()).arg(sameType && t ? QStringLiteral(" (%1)").arg(t->displayName) : QString()));

    QTreeWidgetItem *g = group(tr("Widget"));
    if (sel.size() == 1) {
        addRow(g, tr("name"), makeEditor(QStringLiteral("name"), QStringLiteral("string"), first->name, QStringList(), false),
               tr("Unique name: scripts use it to reach the widget, e.g. %1.text").arg(first->name));
        QLabel *type = new QLabel(t ? t->displayName : first->type, m_tree);
        type->setEnabled(false);
        addRow(g, tr("type"), type, t ? t->description : QString());
    }
    QSpinBox *x = qobject_cast<QSpinBox *>(makeEditor(QStringLiteral("x"), QStringLiteral("int"), first->geometry.x(), QStringList(), false));
    QSpinBox *y = qobject_cast<QSpinBox *>(makeEditor(QStringLiteral("y"), QStringLiteral("int"), first->geometry.y(), QStringList(), false));
    QSpinBox *w = qobject_cast<QSpinBox *>(makeEditor(QStringLiteral("width"), QStringLiteral("int"), first->geometry.width(), QStringList(), false));
    QSpinBox *h = qobject_cast<QSpinBox *>(makeEditor(QStringLiteral("height"), QStringLiteral("int"), first->geometry.height(), QStringList(), false));
    m_x = x; m_y = y; m_w = w; m_h = h;
    addRow(g, QStringLiteral("x"), x);
    addRow(g, QStringLiteral("y"), y);
    addRow(g, tr("width"), w);
    addRow(g, tr("height"), h);

    if (t) {
        foreach (const PropDef &p, t->props) {
            if (!sameType && p.group != QLatin1String("Appearance")) continue;
            QTreeWidgetItem *pg = group(p.group);
            QVariant v = first->props.contains(p.name) ? first->props.value(p.name) : p.def;
            // the page, window or dialog of a showForm button is chosen from a list
            const bool target = p.name == QLatin1String("actionArg") && first->props.value(QStringLiteral("action")).toString() == QLatin1String("showForm");
            addRow(pg, p.name, makeEditor(p.name, target ? QStringLiteral("form") : p.type, v, p.options, false), p.tip);
        }
        if (sel.size() == 1 && !t->events.isEmpty()) {
            QTreeWidgetItem *ev = group(tr("Events"));
            foreach (const QString &e, t->events) {
                QPushButton *b = new QPushButton(first->name + '_' + e, m_tree);
                b->setStyleSheet(QStringLiteral("text-align: left; padding: 2px 6px;"));
                QString name = first->name;
                connect(b, &QPushButton::clicked, this, [this, name, e]() { emit editHandlerRequested(name, e); });
                addRow(ev, e, b, tr("Create or open the handler in the code panel"));
            }
        }
    }
    // collapse rarely used groups
    if (QTreeWidgetItem *ap = m_groups.value(QStringLiteral("Appearance"))) ap->setExpanded(sel.size() > 1 || !sameType);
    m_loading = false;
}

void PropertyEditor::updateGeometryFields()
{
    QList<WidgetItem *> sel = items();
    if (sel.isEmpty() || !m_x) return;
    m_loading = true;
    const QRect r = sel.first()->geometry;
    if (m_x) m_x->setValue(r.x());
    if (m_y) m_y->setValue(r.y());
    if (m_w) m_w->setValue(r.width());
    if (m_h) m_h->setValue(r.height());
    m_loading = false;
}
