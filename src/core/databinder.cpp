#include "databinder.h"
#include "modernwidgets.h"
#include "qrwidgets.h"
#include "chartwidget.h"
#include "datagrid.h"
#include "tablemanager.h"
#include "compat.h"
#include "extrawidgets.h"
#include "importer.h"
#include "widgetfactory.h"

#include <QCalendarWidget>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDateTimeEdit>
#include <QDial>
#include <QLCDNumber>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QSlider>
#include <QSpinBox>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlQueryModel>
#include <QSqlRecord>
#include <QSqlTableModel>
#include <QTableView>
#include <QTimeEdit>
#include <QTimer>
#include <QtMath>
#include <functional>

// QSqlTableModel that can sort by several columns
class GridTableModel : public QSqlTableModel {
public:
    GridTableModel(QObject *parent, const QSqlDatabase &db) : QSqlTableModel(parent, db) {}
    void setOrder(const QString &order) { m_order = order; }
    QString order() const { return m_order; }
protected:
    QString orderByClause() const override { return m_order.isEmpty() ? QSqlTableModel::orderByClause() : QStringLiteral("ORDER BY ") + m_order; }
private:
    QString m_order;
};

namespace {

class FocusOutFilter : public QObject {
public:
    FocusOutFilter(QObject *parent, const std::function<void()> &cb) : QObject(parent), m_cb(cb) {}
protected:
    bool eventFilter(QObject *o, QEvent *e) override
    {
        if (e->type() == QEvent::FocusOut) m_cb();
        return QObject::eventFilter(o, e);
    }
private:
    std::function<void()> m_cb;
};

void fetchAll(QSqlQueryModel *m)
{
    while (m->canFetchMore()) m->fetchMore();
}

QString formatValue(const QVariant &v, int decimals)
{
    if (v.isNull()) return QStringLiteral("-");
    bool ok = false;
    double d = v.toDouble(&ok);
    if (!ok || v.type() == QVariant::String) {
        // numeric strings still get formatted
        if (!ok) return v.toString();
    }
    QLocale loc(QLocale::English);
    if (decimals <= 0) return loc.toString(qint64(qRound64(d)));
    return loc.toString(d, 'f', decimals);
}

// A date field of a record without a date is blank (it used to keep the date of the previous record).
void showEmptyDate(QWidget *w, bool empty)
{
    QDateTimeEdit *d = qobject_cast<QDateTimeEdit *>(w);
    if (!d || qobject_cast<QTimeEdit *>(w)) return;
    d->setSpecialValueText(empty ? QStringLiteral(" ") : QString());
    if (empty) d->setDateTime(d->minimumDateTime());
}

QString sqlLiteral(const QString &s)
{
    return '\'' + QString(s).replace('\'', "''") + '\'';
}

} // namespace

DataBinder::DataBinder(Database *db, bool designMode, QObject *parent)
    : QObject(parent), m_db(db), m_design(designMode)
{
    if (m_db && !m_design) connect(m_db, SIGNAL(dataChanged(QString)), this, SLOT(onDatabaseChanged(QString)));
}

DataBinder::~DataBinder()
{
    unbindAll();
}

void DataBinder::unbindAll()
{
    foreach (const Binding &b, m_bindings) {
        if (QTableView *v = qobject_cast<QTableView *>(b.widget.data())) v->setModel(0);
    }
    m_bindings.clear();
    m_byName.clear();
    qDeleteAll(m_contexts);
    m_contexts.clear();
}

void DataBinder::unbind(QWidget *w)
{
    for (int i = m_bindings.size() - 1; i >= 0; --i) {
        QWidget *bw = m_bindings.at(i).widget.data();
        if (bw && bw != w) continue;
        if (QTableView *v = qobject_cast<QTableView *>(bw)) v->setModel(0);
        m_byName.remove(m_bindings.at(i).item.name.toLower());
        m_bindings.removeAt(i);
    }
}

void DataBinder::updateItem(QWidget *w, const WidgetItem &item)
{
    for (int i = 0; i < m_bindings.size(); ++i)
        if (m_bindings.at(i).widget == w) m_bindings[i].item = item;
}

QWidget *DataBinder::widget(const QString &name) const
{
    QHash<QString, QPointer<QWidget> >::const_iterator it = m_byName.constFind(name.toLower());
    return it == m_byName.constEnd() ? 0 : it.value().data();
}

DataBinder::TableContext *DataBinder::context(const QString &table, bool create)
{
    const QString key = table.toLower();
    TableContext *ctx = m_contexts.value(key);
    if (ctx || !create) return ctx;
    if (!m_db || !m_db->hasTable(table)) return 0;
    ctx = new TableContext;
    ctx->model = new GridTableModel(this, m_db->connection());
    ctx->model->setTable(table);
    ctx->model->setEditStrategy(QSqlTableModel::OnFieldChange);
    m_contexts.insert(key, ctx);
    reloadContext(table, ctx);
    connect(ctx->model, &QAbstractItemModel::dataChanged, this, [this, table]() {
        if (m_updating) return;
        // A grid edit was written to the database: refresh dependent widgets.
        m_updating = true;
        updateFieldWidgets(table);
        foreach (const Binding &b, m_bindings) refreshQueryWidget(b);
        foreach (const Binding &b, m_bindings) {
            QTableView *v = qobject_cast<QTableView *>(b.widget.data());
            if (v && gridTable(v).compare(table, Qt::CaseInsensitive) == 0) emit gridEdited(v);
        }
        m_updating = false;
    });
    return ctx;
}

void DataBinder::reloadContext(const QString &table, TableContext *ctx)
{
    // a table that was re-created with other columns (custom sheets are rebuilt) needs a new record layout
    if (m_db) {
        const QSqlRecord rec = ctx->model->record();
        QStringList names;
        for (int i = 0; i < rec.count(); ++i) names << rec.fieldName(i);
        if (names != m_db->columnNames(ctx->model->tableName(), true)) {
            const QString filter = ctx->model->filter();
            ctx->model->setTable(ctx->model->tableName());
            ctx->model->setFilter(filter);
        }
    }
    Q_UNUSED(table);
    // stay on the same record when the rows are sorted, filtered or changed
    const int idCol = m_design ? -1 : ctx->model->fieldIndex(QStringLiteral("_id"));
    const QVariant id = idCol >= 0 && ctx->row >= 0 ? ctx->model->data(ctx->model->index(ctx->row, idCol)) : QVariant();
    if (!ctx->model->select()) {
        m_lastError = ctx->model->lastError().text();
        emit error(m_lastError);
    }
    if (!m_design) fetchAll(ctx->model);   // the designer only previews the first rows
    int n = ctx->model->rowCount();
    if (id.isValid() && !id.isNull() && !(ctx->row < n && ctx->model->data(ctx->model->index(ctx->row, idCol)) == id))
        for (int r = 0; r < n; ++r) if (ctx->model->data(ctx->model->index(r, idCol)) == id) { ctx->row = r; break; }
    if (n == 0) ctx->row = -1;
    else if (ctx->row < 0) ctx->row = 0;
    else if (ctx->row >= n) ctx->row = n - 1;
}

void DataBinder::attachGridModel(QTableView *view, QAbstractItemModel *model, bool showId)
{
    view->setModel(model);
    QSqlQueryModel *qm = qobject_cast<QSqlQueryModel *>(model);
    if (qm) {
        int idCol = qm->record().indexOf(QStringLiteral("_id"));
        for (int c = 0; c < model->columnCount(); ++c) view->setColumnHidden(c, false);
        if (idCol >= 0 && !showId) view->setColumnHidden(idCol, true);
    }
    DataGridView *grid = qobject_cast<DataGridView *>(view);
    if (grid) grid->modelAttached();
    else {
        view->resizeColumnsToContents();
        for (int c = 0; c < model->columnCount(); ++c)
            if (view->columnWidth(c) > 260) view->setColumnWidth(c, 260);
    }
    view->horizontalHeader()->setStretchLastSection(true);
    if (!view->selectionModel()) return;
    connect(view->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this, view](const QModelIndex &cur, const QModelIndex &) {
        if (m_updating || !cur.isValid()) return;
        QString table = gridTable(view);
        if (!table.isEmpty()) setCurrentRow(table, cur.row());
        emit gridRowSelected(view, cur.row());
    });
}

void DataBinder::bind(QWidget *w, const WidgetItem &item)
{
    if (!w) return;
    Binding b;
    b.widget = w;
    b.item = item;
    m_bindings << b;
    m_byName.insert(item.name.toLower(), w);
    if (!m_db || !m_db->isOpen()) return;

    const QString t = item.type;
    const QString bindTable = item.prop("bindTable").toString().trimmed();
    const QString bindColumn = item.prop("bindColumn").toString().trimmed();
    const QString bindQuery = item.prop("bindQuery").toString().trimmed();

    if (t == QLatin1String("DataGrid")) {
        QTableView *view = static_cast<QTableView *>(w);
        if (DataGridView *g = qobject_cast<DataGridView *>(w)) {
            g->setSource(m_db, this);
            connect(g, &DataGridView::problem, this, &DataBinder::gridProblem, Qt::UniqueConnection);
        }
        view->setProperty("sgabShowId", item.prop("showId", false).toBool());
        view->setProperty("sgabGridFilter", item.prop("filter").toString());
        if (!bindTable.isEmpty()) setGridTable(view, bindTable);
        else if (!bindQuery.isEmpty()) setGridQuery(view, bindQuery);
        return;
    }
    if (TableManagerWidget *tm = qobject_cast<TableManagerWidget *>(w)) {
        // its grid is bound like any other Data Grid
        WidgetItem g;
        g.type = QStringLiteral("DataGrid");
        g.name = item.name + QStringLiteral("_grid");
        g.props = tm->gridProperties();
        tm->grid()->setObjectName(g.name);
        bind(tm->grid(), g);
        tm->setSource(m_db, this);
        return;
    }
    if (t == QLatin1String("RecordNavigator")) {
        RecordNavigator *nav = static_cast<RecordNavigator *>(w);
        nav->setProperty("sgabBindTable", bindTable);
        if (bindTable.isEmpty() || m_design) { updateNavigators(bindTable); return; }
        connect(nav, &RecordNavigator::first, this, [this, nav, bindTable]() { setCurrentRow(bindTable, 0); emit navigated(nav, currentRow(bindTable)); });
        connect(nav, &RecordNavigator::previous, this, [this, nav, bindTable]() { setCurrentRow(bindTable, qMax(0, currentRow(bindTable) - 1)); emit navigated(nav, currentRow(bindTable)); });
        connect(nav, &RecordNavigator::next, this, [this, nav, bindTable]() { setCurrentRow(bindTable, qMin(rowCount(bindTable) - 1, currentRow(bindTable) + 1)); emit navigated(nav, currentRow(bindTable)); });
        connect(nav, &RecordNavigator::last, this, [this, nav, bindTable]() { setCurrentRow(bindTable, rowCount(bindTable) - 1); emit navigated(nav, currentRow(bindTable)); });
        connect(nav, &RecordNavigator::addNew, this, [this, nav, bindTable]() { addRecord(bindTable); emit navigated(nav, currentRow(bindTable)); });
        connect(nav, &RecordNavigator::remove, this, [this, nav, bindTable]() { deleteCurrent(bindTable); emit navigated(nav, currentRow(bindTable)); });
        connect(nav, &RecordNavigator::save, this, [this, bindTable]() {
            TableContext *ctx = context(bindTable);
            if (ctx && !ctx->model->submitAll()) emit error(ctx->model->lastError().text());
            refreshAll();
        });
        context(bindTable);
        updateNavigators(bindTable);
        return;
    }
    if (t == QLatin1String("SearchBox")) {
        if (!m_design) {
            QLineEdit *e = static_cast<QLineEdit *>(w);
            connect(e, &QLineEdit::textChanged, this, [this, e](const QString &text) { applySearch(e, text); });
        }
        return;
    }
    if (t == QLatin1String("Label") && !bindTable.isEmpty() && !bindColumn.isEmpty()) {
        w->setProperty("sgabBindTable", bindTable);
        w->setProperty("sgabBindColumn", bindColumn);
        context(bindTable);
        updateFieldWidgets(bindTable);
        return;
    }
    // Query-driven widgets
    refreshQueryWidget(b);

    // Field widgets bound to a table column
    if (!bindTable.isEmpty() && !bindColumn.isEmpty() &&
        (t == QLatin1String("LineEdit") || t == QLatin1String("TextEdit") || t == QLatin1String("SpinBox") || t == QLatin1String("DoubleSpinBox") ||
         t == QLatin1String("CheckBox") || t == QLatin1String("ComboBox") || t == QLatin1String("DateEdit") || t == QLatin1String("Calendar") ||
         t == QLatin1String("Dial") || t == QLatin1String("TimeEdit") || t == QLatin1String("DateTimeEdit") || t == QLatin1String("ToggleSwitch") ||
         t == QLatin1String("Rating") || t == QLatin1String("ColorPicker") || t == QLatin1String("Tags") || t == QLatin1String("Avatar") ||
         t == QLatin1String("QrCode") || t == QLatin1String("QrScanner"))) {
        w->setProperty("sgabBindTable", bindTable);
        w->setProperty("sgabBindColumn", bindColumn);
        if (!context(bindTable)) {
            m_lastError = QStringLiteral("%1: table '%2' does not exist").arg(item.name, bindTable);
            emit error(m_lastError);
            return;
        }
        if (!m_design) connectField(w);
        updateFieldWidgets(bindTable);
    }
}

void DataBinder::connectField(QWidget *w)
{
    if (QLineEdit *e = qobject_cast<QLineEdit *>(w)) connect(e, SIGNAL(editingFinished()), this, SLOT(onFieldEdited()));
    else if (QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(w)) {
        e->installEventFilter(new FocusOutFilter(e, [this, e]() {
            if (e->document()->isModified()) {
                e->document()->setModified(false);
                QMetaObject::invokeMethod(this, "onFieldEdited", Qt::DirectConnection);
                Q_UNUSED(e);
            }
        }));
        e->setProperty("sgabFocusEdit", true);
    }
    else if (QSpinBox *s = qobject_cast<QSpinBox *>(w)) connect(s, SIGNAL(editingFinished()), this, SLOT(onFieldEdited()));
    else if (QDoubleSpinBox *s = qobject_cast<QDoubleSpinBox *>(w)) connect(s, SIGNAL(editingFinished()), this, SLOT(onFieldEdited()));
    else if (QCheckBox *c = qobject_cast<QCheckBox *>(w)) connect(c, SIGNAL(clicked()), this, SLOT(onFieldEdited()));
    else if (QComboBox *c = qobject_cast<QComboBox *>(w)) connect(c, SIGNAL(activated(int)), this, SLOT(onFieldEdited()));
    else if (QDateEdit *d = qobject_cast<QDateEdit *>(w)) connect(d, SIGNAL(editingFinished()), this, SLOT(onFieldEdited()));
    else if (QCalendarWidget *c = qobject_cast<QCalendarWidget *>(w)) connect(c, SIGNAL(clicked(QDate)), this, SLOT(onFieldEdited()));
    else if (QDateTimeEdit *d = qobject_cast<QDateTimeEdit *>(w)) connect(d, SIGNAL(editingFinished()), this, SLOT(onFieldEdited()));
    else if (QDial *d = qobject_cast<QDial *>(w)) connect(d, SIGNAL(sliderReleased()), this, SLOT(onFieldEdited()));
    else if (RatingWidget *r = qobject_cast<RatingWidget *>(w)) connect(r, SIGNAL(changed(double)), this, SLOT(onFieldEdited()));
    else if (ColorPickerWidget *c = qobject_cast<ColorPickerWidget *>(w)) connect(c, SIGNAL(changed(QString)), this, SLOT(onFieldEdited()));
    else if (ChipsWidget *c = qobject_cast<ChipsWidget *>(w)) connect(c, SIGNAL(changed(QString)), this, SLOT(onFieldEdited()));
    else if (QrScannerWidget *q = qobject_cast<QrScannerWidget *>(w)) connect(q, SIGNAL(scanned(QString)), this, SLOT(onFieldEdited()));
}

void DataBinder::onFieldEdited()
{
    if (m_updating) return;
    QWidget *w = qobject_cast<QWidget *>(sender());
    if (!w) {
        // Invoked from a focus-out filter: find the focused-out plain text edit.
        foreach (const Binding &b, m_bindings)
            if (b.widget && b.widget->property("sgabFocusEdit").toBool() && !b.widget->hasFocus()) {
                QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(b.widget.data());
                QString table = e->property("sgabBindTable").toString();
                QString column = e->property("sgabBindColumn").toString();
                QVariant cur = currentRecord(table).value(column);
                if (cur.toString() != e->toPlainText()) setField(table, column, e->toPlainText());
            }
        return;
    }
    const QString table = w->property("sgabBindTable").toString();
    const QString column = w->property("sgabBindColumn").toString();
    if (table.isEmpty() || column.isEmpty()) return;
    QVariant v = WidgetAdapter::value(w);
    // leaving a field without changing it writes nothing: an empty number shown as 0 or a value outside
    // the widget's range would otherwise overwrite the record
    if (w->property("sgabShown").isValid() && w->property("sgabShown") == v) return;
    if (qobject_cast<QCheckBox *>(w)) v = v.toBool() ? 1 : 0;
    QVariant current = currentRecord(table).value(column);
    if (current.toString() == v.toString() && !(current.isNull() && !v.toString().isEmpty())) return;
    setField(table, column, v);
}

int DataBinder::currentRow(const QString &table) const
{
    TableContext *ctx = m_contexts.value(table.toLower());
    return ctx ? ctx->row : -1;
}

int DataBinder::rowCount(const QString &table)
{
    TableContext *ctx = context(table);
    return ctx ? ctx->model->rowCount() : 0;
}

void DataBinder::setCurrentRow(const QString &table, int row)
{
    TableContext *ctx = context(table);
    if (!ctx) return;
    int n = ctx->model->rowCount();
    if (n == 0) row = -1;
    else row = qBound(0, row, n - 1);
    ctx->row = row;
    bool prev = m_updating;
    m_updating = true;
    updateFieldWidgets(table);
    updateNavigators(table);
    syncGridSelection(table);
    m_updating = prev;
}

QVariantMap DataBinder::currentRecord(const QString &table)
{
    QVariantMap m;
    TableContext *ctx = context(table);
    if (!ctx || ctx->row < 0) return m;
    QSqlRecord rec = ctx->model->record(ctx->row);
    for (int i = 0; i < rec.count(); ++i) m.insert(rec.fieldName(i), rec.value(i));
    return m;
}

bool DataBinder::setField(const QString &table, const QString &column, const QVariant &value)
{
    TableContext *ctx = context(table);
    if (!ctx) return false;
    if (ctx->row < 0) {
        if (addRecord(table) < 0) return false;
    }
    int col = ctx->model->fieldIndex(column);
    if (col < 0) {
        for (int i = 0; i < ctx->model->columnCount(); ++i)
            if (ctx->model->record().fieldName(i).compare(column, Qt::CaseInsensitive) == 0) col = i;
    }
    if (col < 0) { m_lastError = QStringLiteral("No column '%1' in '%2'").arg(column, table); emit error(m_lastError); return false; }
    int row = ctx->row;
    m_updating = true;
    QVariant v = value;
    if (v.type() == QVariant::String && v.toString().isEmpty()) v = QVariant();
    bool ok = ctx->model->setData(ctx->model->index(row, col), v);
    if (!ok) {
        m_lastError = ctx->model->lastError().text();
        emit error(QStringLiteral("Could not save %1.%2: %3").arg(table, column, m_lastError));
    }
    if (ok && recalculateGrids()) reloadContext(table, ctx);
    fetchAll(ctx->model);
    ctx->row = qMin(row, ctx->model->rowCount() - 1);
    updateFieldWidgets(table);
    updateNavigators(table);
    syncGridSelection(table);
    foreach (const Binding &b, m_bindings) refreshQueryWidget(b);
    m_updating = false;
    return ok;
}

int DataBinder::addRecord(const QString &table, const QVariantMap &values)
{
    TableContext *ctx = context(table);
    if (!ctx) return -1;
    QVariant id = m_db->insertRow(table, values);   // emits dataChanged -> refresh (runtime)
    if (!id.isValid()) { emit error(m_db->lastError()); return -1; }
    if (m_design) reloadContext(table, ctx);
    else reloadContext(table, ctx);
    // Move to the new record (match by _id when available, else last row).
    int idCol = ctx->model->fieldIndex(QStringLiteral("_id"));
    int target = ctx->model->rowCount() - 1;
    if (idCol >= 0)
        for (int r = 0; r < ctx->model->rowCount(); ++r)
            if (ctx->model->data(ctx->model->index(r, idCol)) == id) { target = r; break; }
    setCurrentRow(table, target);
    return target;
}

bool DataBinder::deleteCurrent(const QString &table)
{
    TableContext *ctx = context(table);
    if (!ctx || ctx->row < 0) return false;
    int row = ctx->row;
    bool ok = ctx->model->removeRow(row);
    if (!ok) { emit error(ctx->model->lastError().text()); return false; }
    reloadContext(table, ctx);
    ctx->row = qMin(row, ctx->model->rowCount() - 1);
    m_db->notifyChanged(table);
    setCurrentRow(table, ctx->row);
    return true;
}

void DataBinder::updateFieldWidgets(const QString &table)
{
    QVariantMap rec = currentRecord(table);
    bool prev = m_updating;
    m_updating = true;
    foreach (const Binding &b, m_bindings) {
        QWidget *w = b.widget.data();
        if (!w || w->property("sgabBindTable").toString().compare(table, Qt::CaseInsensitive) != 0) continue;
        if (b.item.type == QLatin1String("RecordNavigator")) continue;
        QString column = w->property("sgabBindColumn").toString();
        QVariant v;
        for (QVariantMap::const_iterator it = rec.constBegin(); it != rec.constEnd(); ++it)
            if (it.key().compare(column, Qt::CaseInsensitive) == 0) { v = it.value(); break; }
        bool blocked = w->blockSignals(true);
        if (QLabel *l = qobject_cast<QLabel *>(w)) {
            QString fmt = b.item.prop("format", QStringLiteral("{0}")).toString();
            if (fmt.isEmpty()) fmt = QStringLiteral("{0}");
            l->setText(QString(fmt).replace(QLatin1String("{0}"), v.toString()));
        } else if (qobject_cast<QPlainTextEdit *>(w)) {
            static_cast<QPlainTextEdit *>(w)->setPlainText(v.toString());
            static_cast<QPlainTextEdit *>(w)->document()->setModified(false);
        } else {
            showEmptyDate(w, v.isNull() || v.toString().isEmpty());
            WidgetAdapter::setValue(w, v);
        }
        w->blockSignals(blocked);
        w->setProperty("sgabShown", WidgetAdapter::value(w));
    }
    m_updating = prev;
}

void DataBinder::updateNavigators(const QString &table)
{
    foreach (const Binding &b, m_bindings) {
        RecordNavigator *nav = qobject_cast<RecordNavigator *>(b.widget.data());
        if (!nav) continue;
        QString t = nav->property("sgabBindTable").toString();
        if (t.isEmpty()) { nav->setStatus(QStringLiteral("(no table)")); continue; }
        if (!table.isEmpty() && t.compare(table, Qt::CaseInsensitive) != 0) continue;
        TableContext *ctx = context(t);
        if (!ctx) { nav->setStatus(QStringLiteral("(missing table)")); continue; }
        int n = ctx->model->rowCount();
        nav->setStatus(n == 0 ? QStringLiteral("No records") : QStringLiteral("Record %1 of %2").arg(ctx->row + 1).arg(n));
    }
}

void DataBinder::syncGridSelection(const QString &table)
{
    TableContext *ctx = context(table, false);
    if (!ctx) return;
    foreach (const Binding &b, m_bindings) {
        QTableView *v = qobject_cast<QTableView *>(b.widget.data());
        if (!v || v->model() != ctx->model) continue;
        if (ctx->row < 0) { v->clearSelection(); continue; }
        if (v->currentIndex().row() != ctx->row) {
            int col = qMax(0, v->currentIndex().column());
            if (v->isColumnHidden(col)) for (col = 0; col < ctx->model->columnCount() && v->isColumnHidden(col); ++col) {}
            v->setCurrentIndex(ctx->model->index(ctx->row, col));
            v->scrollTo(ctx->model->index(ctx->row, col));
        }
    }
}

void DataBinder::refreshQueryWidget(const Binding &b)
{
    QWidget *w = b.widget.data();
    if (!w || !m_db || !m_db->isOpen()) return;
    const WidgetItem &item = b.item;
    const QString t = item.type;
    const QString sql = item.prop("bindQuery").toString().trimmed();

    if (t == QLatin1String("KpiCard") && !sql.isEmpty()) {
        QueryResult r = m_db->query(sql);
        KpiCard *k = static_cast<KpiCard *>(w);
        if (!r.ok()) { k->setValueText(QStringLiteral("SQL error")); k->setToolTip(r.error); return; }
        QVariant v = r.rows.isEmpty() || r.rows.first().isEmpty() ? QVariant() : r.rows.first().first();
        k->setValueText(item.prop("prefix").toString() + formatValue(v, item.prop("decimals", 0).toInt()) + item.prop("suffix").toString());
    } else if (t == QLatin1String("Label") && !sql.isEmpty()) {
        QueryResult r = m_db->query(sql);
        QString fmt = item.prop("format", QStringLiteral("{0}")).toString();
        if (fmt.isEmpty()) fmt = QStringLiteral("{0}");
        QString val = !r.ok() ? QStringLiteral("SQL error") : (r.rows.isEmpty() || r.rows.first().isEmpty()) ? QString()
                    : formatValue(r.rows.first().first(), r.rows.first().first().type() == QVariant::Double ? 2 : 0);
        if (r.ok() && !r.rows.isEmpty() && !r.rows.first().isEmpty() && r.rows.first().first().type() == QVariant::String)
            val = r.rows.first().first().toString();
        static_cast<QLabel *>(w)->setText(QString(fmt).replace(QLatin1String("{0}"), val));
    } else if (t == QLatin1String("ProgressBar") && !sql.isEmpty()) {
        static_cast<QProgressBar *>(w)->setValue(m_db->scalar(sql).toInt());
    } else if (t == QLatin1String("Chart")) {
        ChartWidget *c = static_cast<ChartWidget *>(w);
        QString q = sql;
        if (q.isEmpty()) {
            QString table = item.prop("bindTable").toString().trimmed();
            QString label = item.prop("labelColumn").toString().trimmed();
            QString value = item.prop("valueColumn").toString().trimmed();
            QString agg = item.prop("aggregate", QStringLiteral("sum")).toString().toUpper();
            int limit = item.prop("limit", 12).toInt();
            if (limit <= 0) limit = 12;
            if (!table.isEmpty() && !label.isEmpty()) {
                QString vexpr = value.isEmpty() ? QStringLiteral("COUNT(*)")
                              : agg == QLatin1String("NONE") ? Database::quoteIdent(value)
                              : agg == QLatin1String("COUNT") ? QStringLiteral("COUNT(%1)").arg(Database::quoteIdent(value))
                              : QStringLiteral("%1(%2)").arg(agg, Database::quoteIdent(value));
                if (agg == QLatin1String("NONE") && !value.isEmpty())
                    q = QStringLiteral("SELECT %1, %2 FROM %3 LIMIT %4").arg(Database::quoteIdent(label), vexpr, Database::quoteIdent(table)).arg(limit);
                else
                    q = QStringLiteral("SELECT %1, %2 AS v FROM %3 GROUP BY %1 ORDER BY v DESC LIMIT %4")
                            .arg(Database::quoteIdent(label), vexpr, Database::quoteIdent(table)).arg(limit);
            }
        }
        if (q.isEmpty()) return;
        QueryResult r = m_db->query(q);
        if (!r.ok()) { c->setTitle(QStringLiteral("SQL error: ") + r.error); c->clear(); return; }
        c->setTitle(item.prop("title").toString());
        QVariantList rows;
        foreach (const QVariantList &row, r.rows) rows << QVariant(row);
        c->setRows(rows, r.columns.mid(1));
    } else if (t == QLatin1String("Badge") && !sql.isEmpty()) {
        QueryResult r = m_db->query(sql);
        QString fmt = item.prop("format", QStringLiteral("{0}")).toString();
        if (fmt.isEmpty()) fmt = QStringLiteral("{0}");
        QVariant v = r.ok() && !r.rows.isEmpty() && !r.rows.first().isEmpty() ? r.rows.first().first() : QVariant();
        QString val = !r.ok() ? QStringLiteral("SQL error") : v.type() == QVariant::String ? v.toString() : formatValue(v, v.type() == QVariant::Double ? 2 : 0);
        WidgetAdapter::setValue(w, QString(fmt).replace(QLatin1String("{0}"), val));
    } else if (t == QLatin1String("QrCode") && !sql.isEmpty()) {
        QueryResult r = m_db->query(sql);
        if (!r.ok()) { w->setToolTip(QStringLiteral("SQL error: ") + r.error); emit error(QStringLiteral("%1: %2").arg(item.name, r.error)); }
        WidgetAdapter::setValue(w, r.ok() && !r.rows.isEmpty() && !r.rows.first().isEmpty() ? r.rows.first().first().toString() : QString());
    } else if (t == QLatin1String("ProgressRing") && !sql.isEmpty()) {
        QueryResult r = m_db->query(sql);
        if (!r.ok()) { w->setToolTip(QStringLiteral("SQL error: ") + r.error); return; }
        WidgetAdapter::setValue(w, r.rows.isEmpty() || r.rows.first().isEmpty() ? 0.0 : r.rows.first().first().toDouble());
    } else if ((t == QLatin1String("CardList") || t == QLatin1String("Timeline")) && !sql.isEmpty()) {
        QueryResult r = m_db->query(sql);
        if (!r.ok()) { emit error(QStringLiteral("%1: %2").arg(item.name, r.error)); return; }
        ModernFactory::setRows(w, r.rows);
    } else if (t == QLatin1String("ComboBox") || t == QLatin1String("ListBox") || t == QLatin1String("Tags") || t == QLatin1String("TabBar")) {
        QString q = item.prop("itemsQuery").toString().trimmed();
        QString it = item.prop("itemsTable").toString().trimmed();
        QString ic = item.prop("itemsColumn").toString().trimmed();
        if (q.isEmpty() && !it.isEmpty() && !ic.isEmpty())
            q = QStringLiteral("SELECT DISTINCT %1 FROM %2 WHERE %1 IS NOT NULL ORDER BY %1").arg(Database::quoteIdent(ic), Database::quoteIdent(it));
        if (q.isEmpty()) return;
        QueryResult r = m_db->query(q);
        if (!r.ok()) { emit error(QStringLiteral("%1: %2").arg(item.name, r.error)); return; }
        QVariantList items;
        if (t == QLatin1String("ComboBox") && item.prop("addAllItem").toBool()) items << QStringLiteral("(All)");
        foreach (const QVariantList &row, r.rows) if (!row.isEmpty()) items << row.first();
        if (t == QLatin1String("Tags") || t == QLatin1String("TabBar")) w->setProperty("sgabItemsFromDb", true);
        WidgetAdapter::setItems(w, items);
        QString bt = w->property("sgabBindTable").toString();
        if (!bt.isEmpty()) updateFieldWidgets(bt);
    } else if (TableManagerWidget *tm = qobject_cast<TableManagerWidget *>(w)) {
        tm->refresh();
    } else if (t == QLatin1String("DataGrid")) {
        QTableView *v = static_cast<QTableView *>(w);
        if (!v->property("sgabGridQuery").toString().isEmpty()) setGridFilter(v, v->property("sgabGridFilter").toString());
    } else if ((t == QLatin1String("Gauge") || t == QLatin1String("LcdNumber")) && !sql.isEmpty()) {
        QueryResult r = m_db->query(sql);
        if (!r.ok()) { w->setToolTip(QStringLiteral("SQL error: ") + r.error); return; }
        double v = r.rows.isEmpty() || r.rows.first().isEmpty() ? 0.0 : r.rows.first().first().toDouble();
        if (GaugeWidget *g = qobject_cast<GaugeWidget *>(w)) g->setValue(v);
        else if (QLCDNumber *l = qobject_cast<QLCDNumber *>(w)) l->display(v);
    } else if (t == QLatin1String("PivotTable")) {
        QString table = item.prop("bindTable").toString().trimmed();
        QString rf = item.prop("rowField").toString().trimmed();
        if (table.isEmpty() || rf.isEmpty()) return;
        QString cf = item.prop("columnField").toString().trimmed();
        QString vf = item.prop("valueField").toString().trimmed();
        QString agg = item.prop("aggregate", QStringLiteral("sum")).toString().toUpper();
        if (agg != QLatin1String("SUM") && agg != QLatin1String("AVG") && agg != QLatin1String("COUNT") && agg != QLatin1String("MIN") && agg != QLatin1String("MAX"))
            agg = QStringLiteral("SUM");
        QString vexpr = vf.isEmpty() ? QStringLiteral("COUNT(*)") : QStringLiteral("%1(%2)").arg(agg, Database::quoteIdent(vf));
        QString cexpr = cf.isEmpty() ? QStringLiteral("'%1'").arg(vf.isEmpty() ? QStringLiteral("count") : QString(vf).replace('\'', QLatin1String("''")))
                                     : Database::quoteIdent(cf);
        QString where = item.prop("filter").toString().trimmed();
        QString q = QStringLiteral("SELECT %1, %2, %3 FROM %4%5 GROUP BY 1, 2 ORDER BY 1, 2")
                        .arg(Database::quoteIdent(rf), cexpr, vexpr, Database::quoteIdent(table), where.isEmpty() ? QString() : QStringLiteral(" WHERE ") + where);
        QueryResult r = m_db->query(q);
        if (!r.ok()) { emit error(QStringLiteral("%1: %2").arg(item.name, r.error)); return; }
        static_cast<PivotTableWidget *>(w)->setPivot(r.rows.toList(), item.prop("decimals", 0).toInt(), item.prop("showTotals", true).toBool(), rf);
    } else if (t == QLatin1String("TreeView")) {
        QString table = item.prop("bindTable").toString().trimmed();
        QStringList groups;
        foreach (const QString &g, item.prop("groupColumns").toString().split(QLatin1Char(','), SGAB_SKIP_EMPTY))
            if (!g.trimmed().isEmpty()) groups << Database::quoteIdent(g.trimmed());
        if (table.isEmpty() || groups.isEmpty()) return;
        QString vf = item.prop("valueField").toString().trimmed();
        QString where = item.prop("filter").toString().trimmed();
        QString q = QStringLiteral("SELECT %1, %2 FROM %3%4 GROUP BY %1 ORDER BY %1")
                        .arg(groups.join(QStringLiteral(", ")), vf.isEmpty() ? QStringLiteral("COUNT(*)") : QStringLiteral("SUM(%1)").arg(Database::quoteIdent(vf)),
                             Database::quoteIdent(table), where.isEmpty() ? QString() : QStringLiteral(" WHERE ") + where);
        QueryResult r = m_db->query(q);
        if (!r.ok()) { emit error(QStringLiteral("%1: %2").arg(item.name, r.error)); return; }
        static_cast<TreeViewWidget *>(w)->setGroups(r.rows.toList(), groups.size(), item.prop("showCounts", true).toBool(), vf.isEmpty() ? QStringLiteral("Rows") : vf);
    } else if (t == QLatin1String("Spreadsheet")) {
        QString table = item.prop("bindTable").toString().trimmed();
        if (table.isEmpty() || !item.prop("filePath").toString().trimmed().isEmpty()) return;
        SpreadsheetWidget *sw = static_cast<SpreadsheetWidget *>(w);
        if (!m_db->tables().contains(table, Qt::CaseInsensitive)) return;
        int cur = sw->currentSheet();
        sw->clearSheets();
        WorkbookData wb;
        wb.sheets << Importer::tableToSheet(*m_db, table, table);
        sw->loadWorkbook(wb, QString());
        sw->setCurrentSheet(cur);
    }
}

void DataBinder::setGridTable(QWidget *grid, const QString &table)
{
    QTableView *v = qobject_cast<QTableView *>(grid);
    if (!v) return;
    v->setProperty("sgabGridTable", table);
    v->setProperty("sgabGridQuery", QString());
    TableContext *ctx = context(table);
    if (!ctx) {
        m_lastError = QStringLiteral("Grid %1: table '%2' does not exist").arg(grid->objectName(), table);
        emit error(m_lastError);
        v->setModel(0);
        return;
    }
    bool prev = m_updating;
    m_updating = true;
    DataGridView *g = qobject_cast<DataGridView *>(v);
    if (g && !m_design) {
        const bool changed = g->recalculate();
        if (changed) reloadContext(table, ctx);
    }
    attachGridModel(v, ctx->model, v->property("sgabShowId").toBool());
    int idCol = ctx->model->fieldIndex(QStringLiteral("_id"));
    if (idCol >= 0) v->setColumnHidden(idCol, !v->property("sgabShowId").toBool());
    QString f = v->property("sgabGridFilter").toString();
    if (!f.isEmpty() || (g && (!g->orderSql().isEmpty() || !g->filterSql().isEmpty()))) setGridFilter(v, f);
    m_updating = prev;
    syncGridSelection(table);
}

void DataBinder::setGridQuery(QWidget *grid, const QString &sql)
{
    QTableView *v = qobject_cast<QTableView *>(grid);
    if (!v) return;
    v->setProperty("sgabGridTable", QString());
    v->setProperty("sgabGridQuery", sql);
    setGridFilter(v, v->property("sgabGridFilter").toString());
}

QString DataBinder::baseQuery(QWidget *grid) const
{
    return grid->property("sgabGridQuery").toString().trimmed();
}

void DataBinder::setGridFilter(QWidget *grid, const QString &where)
{
    QTableView *v = qobject_cast<QTableView *>(grid);
    if (!v) return;
    v->setProperty("sgabGridFilter", where);
    QStringList parts;
    if (!where.trimmed().isEmpty()) parts << '(' + where + ')';
    QString search = v->property("sgabSearchFilter").toString();
    if (!search.isEmpty()) parts << search;
    DataGridView *g = qobject_cast<DataGridView *>(v);
    if (g && !g->filterSql().isEmpty()) parts << g->filterSql();
    const QString combined = parts.join(QStringLiteral(" AND "));

    QString table = gridTable(v);
    bool prev = m_updating;
    m_updating = true;
    if (!table.isEmpty()) {
        TableContext *ctx = context(table);
        if (ctx) {
            // setFilter would read the rows by itself when the text changes
            if (g) ctx->model->setOrder(g->orderSql());
            ctx->model->setFilter(combined);
            reloadContext(table, ctx);
            updateFieldWidgets(table);
            updateNavigators(table);
            syncGridSelection(table);
            foreach (const Binding &b, m_bindings)
                if (DataGridView *o = qobject_cast<DataGridView *>(b.widget.data())) if (o->model() == ctx->model) o->sourceChanged();
        }
    } else {
        QString base = baseQuery(v);
        if (base.endsWith(';')) base.chop(1);
        if (base.isEmpty()) { m_updating = prev; return; }
        QString sql = combined.isEmpty() ? base : QStringLiteral("SELECT * FROM (%1) WHERE %2").arg(base, combined);
        if (g && !g->orderSql().isEmpty()) sql = QStringLiteral("SELECT * FROM (%1) ORDER BY ").arg(sql) + g->orderSql();
        QSqlQueryModel *m = qobject_cast<QSqlQueryModel *>(v->model());
        if (!m || qobject_cast<QSqlTableModel *>(m)) {
            m = new QSqlQueryModel(v);
            m->setQuery(sql, m_db->connection());
            attachGridModel(v, m, v->property("sgabShowId").toBool());
        } else {
            m->setQuery(sql, m_db->connection());
        }
        if (m->lastError().isValid()) {
            m_lastError = m->lastError().text();
            emit error(QStringLiteral("%1: %2").arg(v->objectName(), m_lastError));
        }
        fetchAll(m);
        if (g) g->sourceChanged();
    }
    m_updating = prev;
}

QString DataBinder::gridTable(QWidget *grid) const
{
    return grid ? grid->property("sgabGridTable").toString() : QString();
}

QVariantMap DataBinder::gridRow(QWidget *grid, int row) const
{
    QVariantMap m;
    QTableView *v = qobject_cast<QTableView *>(grid);
    QSqlQueryModel *qm = v ? qobject_cast<QSqlQueryModel *>(v->model()) : 0;
    if (!qm || row < 0 || row >= qm->rowCount()) return m;
    QSqlRecord rec = qm->record(row);
    for (int i = 0; i < rec.count(); ++i) m.insert(rec.fieldName(i), rec.value(i));
    return m;
}

QVariantList DataBinder::gridRows(QWidget *grid) const
{
    QVariantList out;
    QTableView *v = qobject_cast<QTableView *>(grid);
    if (!v || !v->model()) return out;
    for (int r = 0; r < v->model()->rowCount(); ++r) out << gridRow(grid, r);
    return out;
}

int DataBinder::gridSelectedRow(QWidget *grid) const
{
    QTableView *v = qobject_cast<QTableView *>(grid);
    return v && v->currentIndex().isValid() ? v->currentIndex().row() : -1;
}

void DataBinder::applySearch(QWidget *searchBox, const QString &text)
{
    QString targetName;
    foreach (const Binding &b, m_bindings) if (b.widget == searchBox) targetName = b.item.prop("targetGrid").toString();
    QWidget *grid = widget(targetName);
    if (!grid) { emit error(QStringLiteral("Search box: grid '%1' not found").arg(targetName)); return; }
    QString filter;
    if (!text.trimmed().isEmpty()) {
        QStringList cols;
        QString colsProp;
        foreach (const Binding &b, m_bindings) if (b.widget == searchBox) colsProp = b.item.prop("searchColumns").toString();
        foreach (const QString &c, colsProp.split(',', SGAB_SKIP_EMPTY)) cols << c.trimmed();
        if (cols.isEmpty()) {
            QString table = gridTable(grid);
            if (!table.isEmpty()) cols = m_db->columnNames(table);
            else {
                QSqlQueryModel *qm = qobject_cast<QSqlQueryModel *>(static_cast<QTableView *>(grid)->model());
                if (qm) for (int i = 0; i < qm->record().count(); ++i) cols << qm->record().fieldName(i);
            }
        }
        QStringList ors;
        const QString pattern = sqlLiteral('%' + text.trimmed() + '%');
        foreach (const QString &c, cols) ors << QStringLiteral("CAST(%1 AS TEXT) LIKE %2").arg(Database::quoteIdent(c), pattern);
        if (!ors.isEmpty()) filter = '(' + ors.join(QStringLiteral(" OR ")) + ')';
    }
    grid->setProperty("sgabSearchFilter", filter);
    setGridFilter(grid, grid->property("sgabGridFilter").toString());
}

void DataBinder::refreshWidget(QWidget *w)
{
    foreach (const Binding &b, m_bindings) {
        if (b.widget != w) continue;
        if (QTableView *v = qobject_cast<QTableView *>(w)) {
            QString table = gridTable(v);
            if (!table.isEmpty()) {
                TableContext *ctx = context(table);
                if (ctx) {
                    DataGridView *g = qobject_cast<DataGridView *>(v);
                    if (g && !m_design) g->recalculate();
                    reloadContext(table, ctx);
                    if (g) g->sourceChanged();
                    updateFieldWidgets(table); updateNavigators(table);
                    syncGridSelection(table);
                }
            } else setGridFilter(v, v->property("sgabGridFilter").toString());
        } else {
            refreshQueryWidget(b);
        }
    }
}

void DataBinder::refreshAll()
{
    bool prev = m_updating;
    m_updating = true;
    recalculateGrids();
    for (QHash<QString, TableContext *>::iterator it = m_contexts.begin(); it != m_contexts.end(); ++it) {
        if (!m_db->hasTable(it.value()->model->tableName())) continue;
        reloadContext(it.key(), it.value());
    }
    foreach (const Binding &b, m_bindings)
        if (DataGridView *g = qobject_cast<DataGridView *>(b.widget.data())) if (!gridTable(g).isEmpty()) g->sourceChanged();
    for (QHash<QString, TableContext *>::iterator it = m_contexts.begin(); it != m_contexts.end(); ++it) {
        QString table = it.value()->model->tableName();
        updateFieldWidgets(table);
        updateNavigators(table);
        syncGridSelection(table);
    }
    foreach (const Binding &b, m_bindings) refreshQueryWidget(b);
    m_updating = prev;
}

bool DataBinder::recalculateGrids()
{
    bool changed = false;
    if (m_design) return false;
    foreach (const Binding &b, m_bindings)
        if (DataGridView *g = qobject_cast<DataGridView *>(b.widget.data())) changed = g->recalculate() || changed;
    return changed;
}

void DataBinder::gridProblem(const QString &message)
{
    DataGridView *g = qobject_cast<DataGridView *>(sender());
    emit error(g ? QStringLiteral("%1: %2").arg(g->objectName(), message) : message);
}

void DataBinder::gridWritten(QWidget *grid, const QList<int> &rows)
{
    const QString table = gridTable(grid);
    TableContext *ctx = context(table);
    if (!ctx) return;
    bool prev = m_updating;
    m_updating = true;
    if (rows.isEmpty()) reloadContext(table, ctx);
    else foreach (int r, rows) ctx->model->selectRow(r);
    updateFieldWidgets(table);
    updateNavigators(table);
    foreach (const Binding &b, m_bindings) {
        DataGridView *g = qobject_cast<DataGridView *>(b.widget.data());
        if (g && g != grid && g->model() == ctx->model) g->sourceChanged();
        refreshQueryWidget(b);
    }
    emit gridEdited(grid);
    m_updating = prev;
}

void DataBinder::onDatabaseChanged(const QString &table)
{
    Q_UNUSED(table);
    if (m_updating) {
        // written by a handler that runs during a refresh or a grid edit: refresh when that is done
        if (!m_refreshQueued) {
            m_refreshQueued = true;
            QTimer::singleShot(0, this, [this]() { m_refreshQueued = false; refreshAll(); });
        }
        return;
    }
    // Bindings to tables that did not exist at bind time (e.g. created by an import) are retried.
    QList<Binding> pending;
    foreach (const Binding &b, m_bindings) {
        QString bt = b.item.prop("bindTable").toString().trimmed();
        if (!bt.isEmpty() && !m_contexts.contains(bt.toLower()) && m_db->hasTable(bt)) pending << b;
    }
    if (!pending.isEmpty()) {
        for (int i = m_bindings.size() - 1; i >= 0; --i)
            foreach (const Binding &p, pending) if (m_bindings.at(i).widget == p.widget) { m_bindings.removeAt(i); break; }
        foreach (const Binding &p, pending) if (p.widget) bind(p.widget, p.item);
    }
    refreshAll();
}
