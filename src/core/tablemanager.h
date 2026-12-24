#pragma once
// The Table Manager widget: every table of the app on the left, the chosen one as an Excel-like Data
// Grid on the right. Users can create, rename, copy, empty and delete tables, add, rename, convert and
// remove columns, and import or export Excel files, as far as the app's designer allows it.
#include <QVariant>
#include <QWidget>

class DataBinder;
class DataGridView;
class Database;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QToolButton;

class TableManagerWidget : public QWidget {
    Q_OBJECT
public:
    explicit TableManagerWidget(QWidget *parent = 0);
    void configure(const QVariantMap &props, bool designMode);
    void setSource(Database *db, DataBinder *binder);
    QVariantMap gridProperties() const;
    DataGridView *grid() const { return m_grid; }

    QStringList tables() const;          // the tables shown
    QString currentTable() const { return m_current; }
    void setCurrentTable(const QString &table);
    void refresh();
    bool canChangeStructure() const { return m_structure && !m_design; }

signals:
    void tableSelected(const QString &table);
    void tablesChanged();
    void importRequested();

protected:
    bool event(QEvent *e) override;

private:
    void newTable();
    void tableMenu(const QPoint &globalPos);
    void columnMenu(const QPoint &globalPos);
    QString askName(const QString &title, const QString &label, const QString &text);
    void report(bool ok, const QString &error);

    Database *m_db = 0;
    DataBinder *m_binder = 0;
    bool m_design = false, m_structure = true, m_editable = true, m_filling = false;
    QStringList m_only;
    QString m_current;
    QListWidget *m_list;
    QLineEdit *m_search = 0;
    QLabel *m_title;
    QToolButton *m_new, *m_import, *m_table, *m_columns;
    DataGridView *m_grid;
};
