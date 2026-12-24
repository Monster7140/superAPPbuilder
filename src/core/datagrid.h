#pragma once
// The Data Grid widget: a database table that works like an Excel sheet. On top of QTableView it adds
//  * header filters (tick values, conditions, search) and sorting by several columns,
//  * range selection with Copy / Cut / Paste to and from Excel, fill handle, fill down / right,
//  * undo and redo of every change, insert / duplicate / delete rows, find and replace,
//  * number formats, column types (check box, progress, stars, badge, link), drop-down lists,
//    validation rules, calculated columns (saved in the table), conditional formatting,
//  * a totals row, a status bar (sum / average / count of the selection), frozen columns and zoom.
// All reading and writing goes through SQLite, so filters, totals and rules also work on big tables.
#include "gridcolumns.h"
#include <QBitArray>
#include <QHash>
#include <QPointer>
#include <QTableView>
#include <QVariant>

class DataBinder;
class Database;
class GridFooter;
class GridFrozenView;
class GridHeader;
class GridToolBar;
class QMenu;

class DataGridView : public QTableView {
    Q_OBJECT
public:
    explicit DataGridView(QWidget *parent = 0);
    ~DataGridView();

    // Designer properties (columnSettings, conditionalFormats, frozenColumns, ...). Settings changed
    // by the user in the running app stay as long as the designer text itself does not change.
    void configure(const QVariantMap &props, bool designMode);
    void setSource(Database *db, DataBinder *binder);
    void setModel(QAbstractItemModel *model) override;
    void modelAttached();                 // the binder gave the view a (new) model
    void sourceChanged();                 // rows were re-read
    bool isDesign() const { return m_design; }

    // ---- columns
    QStringList columnNames() const { return m_names; }
    int columnIndex(const QString &name) const;                 // -1 when unknown (case-insensitive, titles too)
    GridColumn column(int logical) const;
    GridColumn column(const QString &name) const { return column(columnIndex(name)); }
    void setColumn(const GridColumn &c);
    void setColumns(const QList<GridColumn> &cols);
    QList<GridColumn> columns() const;                          // every column in the order shown
    QString columnTitle(int logical) const;
    QString columnType(int logical) const;                      // the type in effect
    bool isNumericColumn(int logical) const;
    bool isDateColumn(int logical) const;
    QStringList choices(int logical) const;                     // drop-down list of a column
    QString conditionalFormats() const { return m_rulesText; }
    void setConditionalFormats(const QString &text);
    QStringList ruleErrors() const;
    void setFrozenColumns(int n);
    int frozenColumns() const { return m_frozenCount; }

    // ---- sort and filter
    void sortBy(const QString &spec);                           // "Amount desc, Name"; "" = original order
    void toggleSort(int logical, bool add);
    QString sortSpec() const;
    int sortPosition(int logical, bool *descending) const;      // -1 = not sorted
    QString orderSql() const;
    void setColumnFilter(const QString &column, const GridFilter &f);
    GridFilter columnFilter(const QString &column) const { return m_filters.value(column.toLower()); }
    void clearFilters();
    bool hasFilters() const { return !m_filters.isEmpty(); }
    QString filterSql(const QString &except = QString()) const;
    // Distinct values of a column (as text) with their row counts, under the other columns' filters.
    QList<QPair<QString, int> > distinctValues(const QString &column, int *blanks, int limit = 1000) const;

    // ---- values
    QVariant cellValue(int row, int col) const;
    QString displayText(int row, int col, QColor *color = 0) const;
    QVariant total(int logical, const QString &function = QString()) const;
    QString totalText(int logical) const;
    struct Look { CellStyle style; double bar; QColor barColor; int icon; Look() : bar(-1), icon(-1) {} };
    Look look(int row, int col) const;
    struct Stats { int cells; int count; int numbers; double sum, minimum, maximum; Stats() : cells(0), count(0), numbers(0), sum(0), minimum(0), maximum(0) {} };
    Stats selectionStats() const;

    // ---- editing (every call is one undo step)
    bool canEdit(int logical = -1) const;
    bool canAdd() const;
    bool canDelete() const;
    struct Edit { int row; int column; QVariant value; };
    int setCells(const QList<Edit> &edits, const QString &what, bool parse = true, QString *error = 0);   // cells written
    QVariant addRow(const QVariantMap &values = QVariantMap(), QString *error = 0);
    int duplicateRows();
    int deleteRows(const QList<int> &rows);
    QList<int> selectedRows() const;
    bool undo();
    bool redo();
    void clearHistory() { m_undo.clear(); m_redo.clear(); }     // after the table itself changed
    QString undoText() const;
    QString redoText() const;
    QString copyText(bool headers = false) const;
    int pasteText(const QString &text, QString *error = 0);
    void clearCells();
    void fill(bool down);                                       // Ctrl+D / Ctrl+R
    void fillTo(const QRect &from, const QRect &to);            // the fill handle; (column, row) in the order shown
    QString validate(int logical, QVariant *value, qlonglong rowId = -1) const;   // "" = fine
    bool find(const QString &text, bool forward = true, bool wholeCell = false, bool matchCase = false);
    int replaceAll(const QString &text, const QString &with, bool wholeCell = false, bool matchCase = false);
    bool recalculate();                                         // calculated columns; true when something changed
    bool exportTo(const QString &path, QString *error = 0) const;
    SheetData toSheet() const;                                  // what is shown, with titles, formats and totals

    static QVariant seriesValue(const QList<QVariant> &src, int i);          // continues 1, 2, 3 / dates / Mon, Tue
    static QList<QStringList> splitCells(const QString &text);               // tab-separated clipboard text
    static QString quotedCell(QString text);

    void setZoom(int percent);
    int zoom() const { return m_zoom; }
    void autoFitColumns();
    void setRangeSelected(int row, int visualColumn, int rows, int columns);
    QRect selectedRange() const;                                // (visual column, row, columns, rows)

    // used by the header, footer, frozen part, delegate and dialogs
    QMenu *headerMenu(int logical);
    QMenu *cellMenu();
    void showFilterMenu(int logical, const QPoint &globalPos);
    void showFind(bool replace);
    void showColumnSettings();
    void showTotalsMenu(int logical, const QPoint &globalPos);
    bool commitEditor(const QModelIndex &index, const QVariant &value);
    void editorFinished(bool moveDown) { m_moveDown = moveDown; }
    bool showsTotals() const { return m_totals; }
    bool showsStatus() const { return m_status; }
    bool filterButtons() const { return m_filterButtons; }
    bool isSortable() const { return m_sortable; }
    bool isCurrentRowTinted(int row) const { return !m_design && m_cellsMode && currentIndex().row() == row; }
    QString statusText() const;
    QString tableName() const;
    Database *database() const { return m_db; }
    QString rowCountText() const;

signals:
    void cellEdited(int row, const QString &column, const QVariant &value, const QVariant &before);
    void rowAdded(const QVariant &id);
    void rowsDeleted(int count);
    void filterChanged();
    void cellActivated(int row, const QString &column, const QVariant &value);   // double click or Enter on a read-only cell
    void problem(const QString &message);
    void layoutChanged();

public slots:
    void applyFilterAndSort();
    void setTotalsVisible(bool on);

protected:
    bool edit(const QModelIndex &index, EditTrigger trigger, QEvent *event) override;
    void closeEditor(QWidget *editor, QAbstractItemDelegate::EndEditHint hint) override;
    void keyPressEvent(QKeyEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void updateGeometries() override;
    void changeEvent(QEvent *e) override;
    void selectionChanged(const QItemSelection &a, const QItemSelection &b) override;
    void currentChanged(const QModelIndex &cur, const QModelIndex &prev) override;
public:
    void scrollTo(const QModelIndex &index, ScrollHint hint = EnsureVisible) override;

private:
    friend class GridFrozenView;
    struct CellChange { qlonglong id; QString column; QVariant before, after; };
    struct RowData { qlonglong id; QVariantMap values; };
    struct Command { QString text; QList<CellChange> cells; QList<RowData> inserted, removed; };

    bool run(Command *c, bool forward, QString *error = 0);
    bool push(Command c, QString *error = 0);
    void reread(const QList<int> &rows);
    qlonglong rowId(int row) const;
    int rowOfId(qlonglong id) const;
    QString source() const;                      // quoted table or "(query)", without the user's filters
    QString shownSql() const;                    // the statement behind the rows shown
    void applyColumns();
    void refreshRules() const;
    void layoutParts();
    int footerHeight() const;
    void syncFrozen();
    void saveLayout();
    void loadLayout();
    QList<int> shownColumns() const;             // logical indexes, left to right
    QRect fillHandle() const;
    void beep(const QString &message);
    QVariant parseInput(int logical, const QString &text, int row, QString *error) const;
    GridColumn &settings(const QString &name);

    Database *m_db = 0;
    DataBinder *m_binder = 0;
    bool m_design = false, m_editable = true, m_allowAdd = true, m_allowDelete = true, m_customize = true;
    bool m_sortable = true, m_filterButtons = true, m_totals = false, m_status = false, m_cellsMode = true, m_wrap = false, m_remember = false;
    bool m_moveDown = false, m_inGeometry = false, m_applying = false, m_filling = false, m_layoutLoaded = false;
    int m_rowHeight = 24, m_zoom = 100, m_frozenCount = 0;
    QString m_columnsText, m_rulesText, m_rulesDesigned, m_sortDesigned;
    QList<GridColumn> m_columns;                 // settings, in the wanted order
    QStringList m_names, m_types;                // of the model
    int m_keyColumn = -1;                        // INTEGER PRIMARY KEY column of the model
    QList<QPair<QString, bool> > m_sort;         // column, descending
    QHash<QString, GridFilter> m_filters;        // lower-case column
    QList<Command> m_undo, m_redo;
    QRect m_fillFrom, m_fillTo;                  // while dragging the fill handle
    QStringList m_designErrors;

    // conditional formatting, evaluated by SQLite when first needed
    mutable bool m_rulesDirty = true;
    mutable QList<GridRule> m_rules;
    struct RuleHits { QBitArray rows; double low, high; RuleHits() : low(0), high(0) {} };
    mutable QList<RuleHits> m_hits;
    mutable QHash<QString, QVariant> m_totalCache;
    mutable QHash<int, QStringList> m_choiceCache;

    GridHeader *m_header;
    GridFooter *m_footer;
    GridToolBar *m_toolbar = 0;
    GridFrozenView *m_frozen = 0;
    QPointer<QWidget> m_find;
};
