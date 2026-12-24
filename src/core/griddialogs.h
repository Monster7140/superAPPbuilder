#pragma once
// Pop-ups and dialogs of the Data Grid: the header filter menu, find and replace, and the column
// settings dialog (used by the designer and, when the app allows it, by the app's users).
#include "gridcolumns.h"
#include <QDialog>
#include <QFrame>

class DataGridView;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QTableWidget;

class GridFilterPopup : public QFrame {
    Q_OBJECT
public:
    GridFilterPopup(DataGridView *grid, const QString &column, QWidget *parent = 0);
    GridFilter filter() const;
public slots:
    void applyFilter();
private:
    void updateOperands();
    void searchValues(const QString &text);
    DataGridView *m_grid;
    QString m_column;
    QComboBox *m_op;
    QLineEdit *m_a, *m_b, *m_search;
    QListWidget *m_values;
    QCheckBox *m_all;
};

class GridFindDialog : public QDialog {
    Q_OBJECT
public:
    GridFindDialog(DataGridView *grid, bool replace);
    void setReplaceVisible(bool on);
private:
    void next(bool forward);
    DataGridView *m_grid;
    QLineEdit *m_find, *m_replace;
    QCheckBox *m_case, *m_whole;
    QLabel *m_status, *m_replaceLabel;
    QList<QWidget *> m_replaceParts;
};

// Edits the columnSettings and conditionalFormats texts in a table: one line per column.
class GridColumnsDialog : public QDialog {
    Q_OBJECT
public:
    // names / types: the columns of the table; tables: "Table.Column" suggestions for drop-down lists
    GridColumnsDialog(const QStringList &names, const QStringList &types, const QString &columnSettings,
                      const QString &conditionalFormats, QWidget *parent = 0);
    QString columnSettings() const;
    QString conditionalFormats() const;
private:
    void addRow(const GridColumn &c, const QString &type, bool fixedName);
    void moveRow(int by);
    void checkRules();
    QTableWidget *m_table;
    QPlainTextEdit *m_rules;
    QLabel *m_note;
    QStringList m_names;
};
