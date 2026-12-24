#pragma once
#include "database.h"
#include "project.h"
#include <QHash>
#include <QObject>
#include <QPointer>

class QAbstractItemModel;
class GridTableModel;
class QSqlQueryModel;
class QTableView;
class RecordNavigator;

// Keeps widgets synchronized with SQLite:
//  * field widgets (text box, number box, check box, date...) bound to table.column show the
//    table's *current record* and write edits straight back to the database;
//  * Data Grids bound to the same table share one model, so selecting a row moves the current
//    record for every bound field and navigator;
//  * query-bound widgets (KPI cards, charts, labels, progress bars, list items) re-query whenever
//    the database changes, from any source (grid edit, script, import).
class DataBinder : public QObject {
    Q_OBJECT
public:
    DataBinder(Database *db, bool designMode, QObject *parent = 0);
    ~DataBinder();

    void bind(QWidget *w, const WidgetItem &item);
    void unbindAll();
    void updateItem(QWidget *w, const WidgetItem &item);   // properties changed by code: later refreshes use them
    void unbind(QWidget *w);              // also drops bindings of deleted widgets
    QWidget *widget(const QString &name) const;

    // Current-record API (used by RecordNavigator and the script API)
    int currentRow(const QString &table) const;
    int rowCount(const QString &table);
    void setCurrentRow(const QString &table, int row);
    QVariantMap currentRecord(const QString &table);
    bool setField(const QString &table, const QString &column, const QVariant &value);
    int addRecord(const QString &table, const QVariantMap &values = QVariantMap());
    bool deleteCurrent(const QString &table);

    // Grid API
    void setGridTable(QWidget *grid, const QString &table);
    void setGridQuery(QWidget *grid, const QString &sql);
    void setGridFilter(QWidget *grid, const QString &where);
    // A Data Grid wrote to its table: read these rows again (none = all of them) and refresh everything
    // that depends on the table.
    void gridWritten(QWidget *grid, const QList<int> &rows);
    QString gridTable(QWidget *grid) const;
    QVariantMap gridRow(QWidget *grid, int row) const;
    QVariantList gridRows(QWidget *grid) const;
    int gridSelectedRow(QWidget *grid) const;

    void refreshWidget(QWidget *w);
    QString lastError() const { return m_lastError; }

public slots:
    void refreshAll();

signals:
    void gridRowSelected(QWidget *grid, int row);
    void gridEdited(QWidget *grid);
    void navigated(QWidget *navigator, int row);
    void error(const QString &message);

private slots:
    void onDatabaseChanged(const QString &table);
    void onFieldEdited();
    void gridProblem(const QString &message);

private:
    struct TableContext {
        GridTableModel *model = 0;
        int row = -1;
    };
    struct Binding {
        QPointer<QWidget> widget;
        WidgetItem item;
    };
    TableContext *context(const QString &table, bool create = true);
    bool recalculateGrids();              // calculated columns; true when a table changed
    void reloadContext(const QString &table, TableContext *ctx);
    void updateFieldWidgets(const QString &table);
    void updateNavigators(const QString &table);
    void syncGridSelection(const QString &table);
    void refreshQueryWidget(const Binding &b);
    void applySearch(QWidget *searchBox, const QString &text);
    void connectField(QWidget *w);
    void attachGridModel(QTableView *view, QAbstractItemModel *model, bool showId);
    QString baseQuery(QWidget *grid) const;

    Database *m_db;
    bool m_design;
    bool m_updating = false;
    bool m_refreshQueued = false;
    QString m_lastError;
    QHash<QString, TableContext *> m_contexts;   // lower-case table -> context
    QList<Binding> m_bindings;
    QHash<QString, QPointer<QWidget> > m_byName;
};
