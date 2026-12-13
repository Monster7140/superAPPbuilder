#pragma once
#include "sheetbuilder.h"
#include <QDialog>

class Database;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
class QTableWidget;
class QTreeWidget;

// "Design a custom sheet": pick columns from any imported tables (from any Excel files and tabs),
// join tables, add Excel-style formulas, filter, group and sort, preview live, then save it as a
// new table (rebuilt automatically when the sources change) and/or export it to Excel.
class SheetBuilderDialog : public QDialog {
    Q_OBJECT
public:
    explicit SheetBuilderDialog(Database *db, QWidget *parent = 0, const QString &editName = QString());
    SheetDefinition definition() const;
    void setDefinition(const SheetDefinition &d);
    QString builtTable() const { return m_built; }

public slots:
    bool preview();
    bool save();
    void exportExcel();

private slots:
    void loadExisting(int index);
    void deleteExisting();
    void sourcesChanged();
    void addJoin();
    void removeJoin();
    void addColumnFromTree();
    void addFormula();
    void removeColumn();
    void moveColumn(int delta);

private:
    void fillTree();
    void addColumnRow(const QString &title, const QString &expr);
    QStringList tableList() const;

    Database *m_db;
    QString m_built;
    bool m_loading = false;
    QComboBox *m_existing;
    QLineEdit *m_name;
    QComboBox *m_from;
    QTableWidget *m_joins;
    QTreeWidget *m_tree;
    QTableWidget *m_columns;
    QLineEdit *m_filter;
    QLineEdit *m_sort;
    QSpinBox *m_limit;
    QCheckBox *m_distinct;
    QTableWidget *m_preview;
    QPlainTextEdit *m_sql;
    QLabel *m_status;
};
